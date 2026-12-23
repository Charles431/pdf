#include "tasks.h"
#include "formula.h"
#include <QDir>
#include <QFile>
#include <QHash>
#include <QSet>
#include <QRawFont>
#include <QRandomGenerator>
#include <QtEndian>
#include <windows.h>
#include <fontsub.h>
#include <cmath>
namespace studio {
namespace {
// PDFium coalesces fonts by base name when it regenerates a stream.
// Give each subset a separate identity, retaining the original glyph indices.
QByteArray identifySubset(QByteArray ttf) {
    auto valid = [&](qint64 offset, qint64 size) {
        check(offset >= 0 && offset + size <= ttf.size(), "字体子集结构异常。", "Invalid subset table.");
    };
    auto u16 = [&](qint64 at) {
        valid(at, 2);
        return qFromBigEndian<quint16>(ttf.constData() + at);
    };
    auto u32 = [&](qint64 at) {
        valid(at, 4);
        return qFromBigEndian<quint32>(ttf.constData() + at);
    };
    auto set32 = [&](qint64 at, quint32 val) {
        valid(at, 4);
        qToBigEndian(val, ttf.data() + at);
    };
    auto sum = [&](qint64 from, qint64 len) {
        quint32 s = 0;
        for (qint64 k = from; k < from + len; k += 4)
            s += u32(k);
        return s;
    };
    QByteArray tag;
    for (int i = 0; i < 6; ++i)
        tag.append(char('A' + QRandomGenerator::global()->bounded(26)));
    tag.append('+');
    int rec = 0;
    qint64 head = 0;
    for (int i = 0; i < u16(4); ++i) {
        int at = 12 + 16 * i;
        valid(at, 16);
        if (ttf.mid(at, 4) == "name")
            rec = at;
        if (ttf.mid(at, 4) == "head")
            head = u32(at + 8);
    }
    check(rec && head, "字体缺少名称表。", "Missing font tables.");
    qint64 base = u32(rec + 8), len = u32(rec + 12);
    valid(base, len);
    auto count = u16(base + 2), offset = u16(base + 4);
    check(6 + 12 * count <= offset && offset <= len, "字体命名异常。", "Malformed name records.");
    QByteArray table = ttf.mid(base, len);
    for (int i = 0; i < count; ++i) {
        int r = 6 + i * 12;
        auto id = u16(base + r + 6);
        if (id != 1 && id != 3 && id != 4 && id != 6 && id != 16 && id != 21)
            continue;
        int start = offset + u16(base + r + 10), size = u16(base + r + 8);
        check(start + size <= len && table.size() + size + 14 < 65536, "名称表越界。",
              "Name table overflow.");
        QByteArray name;
        for (char ch : tag) {
            if (u16(base + r) != 1)
                name.append('\0');
            name.append(ch);
        }
        name += table.mid(start, size);
        qToBigEndian<quint16>(name.size(), table.data() + r + 8);
        qToBigEndian<quint16>(table.size() - offset, table.data() + r + 10);
        table += name;
    }
    while (ttf.size() % 4)
        ttf.append('\0');
    auto dest = ttf.size();
    ttf += table;
    while (ttf.size() % 4)
        ttf.append('\0');
    set32(rec + 4, sum(dest, table.size()));
    set32(rec + 8, dest);
    set32(rec + 12, table.size());
    set32(head + 8, 0);
    set32(head + 8, 0xB1B0AFBAu - sum(0, ttf.size()));
    return ttf;
}
QByteArray subset(QString name, const QString& text) {
    // Select only known installed Windows fonts. No file paths from a PDF.
    const QStringList allowed = {"Deng",    "Dengb", "simhei", "simkai",  "simfang", "arial",
                                 "arialbd", "times", "cour",   "calibri", "simsun",  "msyh"};
    check(allowed.contains(name), "所选字体不在支持列表内。", "Unsupported font.");
    bool collection = name == "simsun" || name == "msyh";
    QFile file(
        QDir(qEnvironmentVariable("WINDIR")).filePath("Fonts/" + name + (collection ? ".ttc" : ".ttf")));
    check(file.open(QIODevice::ReadOnly), "本机缺少所选字体，请更换字体。",
          "Selected font is not installed.");
    QByteArray raw = file.readAll();
    QRawFont font(raw, 20);
    auto os = font.fontTable("OS/2");
    check(font.isValid() && os.size() >= 10 && (qFromBigEndian<quint16>(os.constData() + 8) & 0x0306) == 0,
          "字体不允许可编辑嵌入或子集化，请更换字体。", "Font embedding or subsetting is unavailable.");
    for (auto c : text)
        check(c.isPrint() && !c.isSurrogate() && font.supportsCharacter(c.unicode()),
              "字体缺字或含不支持的字符，请换用等线或黑体。",
              "Missing glyph or unsupported character. Try DengXian.");
    unsigned char* data = nullptr;
    ULONG capacity = 0, written = 0;
    auto error = CreateFontPackage(
        reinterpret_cast<const unsigned char*>(raw.constData()), raw.size(), &data, &capacity, &written,
        TTFCFP_FLAGS_SUBSET | (collection ? TTFCFP_FLAGS_TTC : 0), 0, TTFCFP_SUBSET, 0, TTFCFP_MS_PLATFORMID,
        TTFCFP_UNICODE_CHAR_SET, text.utf16(), text.size(), malloc, realloc, free, nullptr);
    std::unique_ptr<unsigned char, decltype(&free)> result(data, free);
    check(!error && data && written > 0 && written <= capacity, "无法生成字体子集，请更换字体。",
          "Font subsetting failed.");
    return identifySubset(QByteArray(reinterpret_cast<char*>(data), written));
}
// A glyph ID is not a character code. Some common fonts map space to glyph
// 3, which some extraction paths discard. Assign explicit CIDs instead.
Font loadMapped(FPDF_DOCUMENT doc, const QByteArray& ttf, const QString& text, QList<uint32_t>& codes) {
    QRawFont face(ttf, 20);
    auto glyphs = face.glyphIndexesForString(text);
    check(face.isValid() && glyphs.size() == text.size(), "子集无法逐字映射。", "Cannot map subset glyphs.");
    QByteArray map(2 * 256, 0);
    QMap<ushort, quint16> unicode;
    QStringList pairs;
    auto hex = [](quint16 v) { return QString("<%1>").arg(v, 4, 16, QChar('0')).toUpper(); };
    for (int i = 0; i < text.size(); ++i) {
        ushort c = text[i].unicode();
        check(glyphs[i] && glyphs[i] <= 65535, "嵌入后有字形缺失。", "Subset is missing a glyph.");
        if (!unicode.contains(c)) {
            quint16 id = c == 32 ? 32 : quint16(map.size() / 2);
            if (id != 32)
                map.append(2, '\0');
            qToBigEndian<quint16>(glyphs[i], map.data() + 2 * id);
            unicode[c] = id;
            pairs << hex(id) + " " + hex(c) + "\n";
        }
        codes.append(unicode[c]);
    }
    QByteArray cmap = "/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n"
                      "/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n"
                      "/CMapName /Studio-UCS def\n/CMapType 2 def\n1 begincodespacerange\n<0000> "
                      "<FFFF>\nendcodespacerange\n";
    for (int i = 0; i < pairs.size(); i += 100) {
        auto batch = pairs.mid(i, 100);
        cmap +=
            QByteArray::number(batch.size()) + " beginbfchar\n" + batch.join("").toLatin1() + "endbfchar\n";
    }
    cmap += "endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n";
    return Font(FPDFText_LoadCidType2Font(doc, reinterpret_cast<const uint8_t*>(ttf.constData()), ttf.size(),
                                          cmap.constData(), reinterpret_cast<const uint8_t*>(map.constData()),
                                          map.size()));
}
QString matchedFont(QString base, const QString& text) {
    auto name = base.toLower();
    bool latin = std::all_of(text.cbegin(), text.cend(), [](QChar c) { return c.unicode() <= 255; });
    if (name.contains("宋体") || name.contains("song") || name.contains("simsun"))
        return "simsun";
    if (name.contains("微软雅黑") || name.contains("yahei"))
        return "msyh";
    if (name.contains("楷体") || name.contains("kaiti"))
        return "simkai";
    if (name.contains("黑体") || name.contains("heiti"))
        return "simhei";
    if (latin && name.contains("calibri"))
        return "calibri";
    if (latin && name.contains("times"))
        return "times";
    if (latin && name.contains("courier"))
        return "cour";
    if (latin && (name.contains("arial") || name.contains("helvetica")))
        return name.contains("bold") ? "arialbd" : "arial";
    for (QString f : {"simsun", "simhei", "simkai", "simfang", "msyh"})
        if (name.contains(f))
            return f;
    return name.contains("bold") || name.contains("dengb") ? "Dengb" : "Deng";
}
QByteArray autoSubset(const QString& base, const QString& text) {
    QStringList choices{matchedFont(base, text), "Deng", "msyh", "simsun", "simhei", "arial"};
    choices.removeDuplicates();
    for (const auto& family : choices) {
        try {
            return subset(family, text);
        } catch (const QString&) {
            // A different installed face may cover all glyphs and allow subsetting.
        }
    }
    throw tr2("没有找到能完整嵌入这段文字的本机字体。请检查字体或分段输入。",
              "No installed embeddable font covers this text. Check fonts or split the run.");
}
void place(FPDF_PAGE p, Obj& obj, int index, const FS_MATRIX& m) {
    check(obj && FPDFPageObj_SetMatrix(obj.get(), &m), "无法设置对象位置。", "Cannot position object.");
    // PDFium adopts the pointer on entry, including the failure path.
    check(FPDFPage_InsertObjectAtIndex(p, obj.release(), index), "无法插入对象。", "Cannot insert object.");
}
QString compact(QString s) {
    return s.simplified().remove(' ');
}
// PDFium's FPDF_TEXTPAGE collapses consecutive U+0020 spaces into a single
// space and may trim or synthesize spaces at object boundaries. Keep interior
// space presence vs absence strict; exact multi-space widths are checked below.
QString normalizeSpaces(QString s) {
    s = s.trimmed();
    QString out;
    out.reserve(s.size());
    bool inSpace = false;
    for (QChar c : s) {
        if (c == QChar(' ')) {
            if (!inSpace) {
                out.append(c);
                inSpace = true;
            }
        } else {
            out.append(c);
            inSpace = false;
        }
    }
    return out;
}
void verifyConsecutiveSpaces(FPDF_PAGE page, int objIndex, const QString& expectedText, float fontSize) {
    const QString trimmed = expectedText.trimmed();
    if (!trimmed.contains(u"  "))
        return;
    QList<int> runs;
    int count = 0;
    for (QChar c : trimmed) {
        if (c == QChar(' '))
            ++count;
        else if (count > 0) {
            runs.append(count);
            count = 0;
        }
    }
    if (runs.isEmpty())
        return;
    auto targetObj = FPDFPage_GetObject(page, objIndex);
    check(targetObj && FPDFPageObj_GetType(targetObj) == FPDF_PAGEOBJ_TEXT,
          "重开后目标文字对象异常，修改已取消。", "Target text object invalid after reopen.");
    FS_MATRIX m{};
    float spaceW = 0;
    auto font = FPDFTextObj_GetFont(targetObj);
    check(font && FPDFPageObj_GetMatrix(targetObj, &m) &&
              FPDFFont_GetGlyphWidth(font, 32, fontSize, &spaceW) && std::isfinite(spaceW) && spaceW > 0,
          "无法核对连续空格宽度，修改已取消。", "Cannot verify consecutive space widths.");
    double det = double(m.a) * m.d - double(m.b) * m.c;
    check(det > 1.e-6, "目标文字矩阵异常，修改已取消。", "Invalid target text matrix.");
    Text tp(FPDFText_LoadPage(page));
    check(bool(tp), "无法加载文字层以核对空格。", "Cannot load text page to verify spaces.");
    struct GlyphPos {
        ushort ch;
        double lx;
    };
    QList<GlyphPos> chars;
    const int n = FPDFText_CountChars(tp.get());
    for (int i = 0; i < n; ++i) {
        if (FPDFText_IsGenerated(tp.get(), i) != 0 || FPDFText_GetTextObject(tp.get(), i) != targetObj)
            continue;
        auto u = FPDFText_GetUnicode(tp.get(), i);
        double px = 0, py = 0;
        if (!u || u > 0xffff || !FPDFText_GetCharOrigin(tp.get(), i, &px, &py))
            continue;
        double lx = ((px - m.e) * m.d - (py - m.f) * m.c) / det;
        chars.append({ushort(u), lx});
    }
    while (!chars.isEmpty() && chars.first().ch == ' ')
        chars.removeFirst();
    while (!chars.isEmpty() && chars.last().ch == ' ')
        chars.removeLast();
    QList<double> gaps;
    for (qsizetype i = 0; i + 1 < chars.size(); ++i)
        if (chars[i].ch == ' ')
            gaps.append(chars[i + 1].lx - chars[i].lx);
    check(gaps.size() == runs.size(), "重开后空格数量不符，修改已取消。",
          "Space count changed after reopening.");
    const double tol = qMax(0.25, 0.25 * spaceW);
    for (qsizetype i = 0; i < runs.size(); ++i)
        check(qAbs(gaps[i] - runs[i] * spaceW) <= tol, "重开后连续空格间距不符，修改已取消。",
              "Consecutive space width changed after reopening.");
}
struct Run {
    QString text;
    QList<float> x;
    bool usable = true;
};
using Runs = QHash<int, Run>;
// Capture real character origins (excluding PDFium's inferred spaces). Work in
// the object's local coordinates so page rotation and scale do not enter TJ.
Runs origins(FPDF_PAGE page, FPDF_TEXTPAGE text) {
    QHash<FPDF_PAGEOBJECT, int> ids;
    for (int i = 0; i < FPDFPage_CountObjects(page); ++i) {
        auto obj = FPDFPage_GetObject(page, i);
        if (FPDFPageObj_GetType(obj) == FPDF_PAGEOBJ_TEXT)
            ids.insert(obj, i);
    }
    Runs runs;
    const int count = FPDFText_CountChars(text);
    for (int i = 0; i < count; ++i) {
        if (FPDFText_IsGenerated(text, i) != 0)
            continue;
        auto obj = FPDFText_GetTextObject(text, i);
        auto id = ids.value(obj, -1);
        if (id < 0)
            continue;
        auto& r = runs[id];
        if (!r.usable)
            continue;
        FS_MATRIX m{};
        double px, py;
        auto ch = FPDFText_GetUnicode(text, i);
        if (!ch || ch > 0xffff || !FPDFText_GetCharOrigin(text, i, &px, &py) ||
            !FPDFPageObj_GetMatrix(obj, &m)) {
            r.usable = false;
            continue;
        }
        double det = double(m.a) * m.d - double(m.b) * m.c;
        if (det <= 1.e-6) {
            r.usable = false;
            continue;
        }
        double x = ((px - m.e) * m.d - (py - m.f) * m.c) / det;
        double y = ((py - m.f) * m.a - (px - m.e) * m.b) / det;
        if (!std::isfinite(x) || !std::isfinite(y) || qAbs(y) > .005 ||
            (r.x.isEmpty() ? qAbs(x) > .005 : x <= r.x.back())) {
            r.usable = false;
            continue;
        }
        r.x.append(float(x));
        r.text += QChar(ushort(ch));
    }
    return runs;
}
bool sameCjkGrid(const QString& a, const QString& b) {
    auto han = [](QChar c) { return c.script() == QChar::Script_Han; };
    return a.size() == b.size() && std::all_of(a.cbegin(), a.cend(), han) &&
           std::all_of(b.cbegin(), b.cend(), han);
}
// PDFium can drop Tc/Tw when rewriting a Word-exported stream. The first
// reopen removes that implicit character spacing, so explicit advances can
// now reproduce the source without counting it twice.
QByteArray preserveSpacing(QByteArray bytes, const Runs& before, const QList<Object>& expected,
                           const Change& edit, float oldSize) {
    Pdf candidate({bytes});
    auto page = candidate.page(edit.page);
    auto now = objects(page.get());
    if (now.size() != expected.size())
        return bytes; // final verification will reject
    Text text(FPDFText_LoadPage(page.get()));
    auto after = origins(page.get(), text.get());
    text.reset();
    bool changed = false;
    for (qsizetype i = 0; i < now.size(); ++i) {
        const auto& old = expected.at(i);
        const auto& fresh = now.at(i);
        if (old.kind != FPDF_PAGEOBJ_TEXT || fresh.kind != old.kind || !fresh.reason.isEmpty())
            continue;
        auto from = before.constFind(old.index), to = after.constFind(fresh.index);
        if (from == before.cend() || to == after.cend() || !from->usable || !to->usable ||
            from->x.size() < 2 || from->x.size() != to->x.size())
            continue;
        bool replacing = old.index == edit.index && edit.op == Op::Replace;
        if (replacing &&
            (qAbs(edit.size - oldSize) > .005f || !edit.font.isEmpty() || !sameCjkGrid(from->text, to->text)))
            continue;
        if (!replacing && from->text != to->text)
            continue;
        bool moved = false;
        for (qsizetype k = 1; k < from->x.size(); ++k)
            if (qAbs(from->x[k] - to->x[k]) > .0005) {
                moved = true;
                break;
            }
        if (!moved)
            continue;
        auto obj = FPDFPage_GetObject(page.get(), fresh.index);
        check(FPDFText_SetPositions(obj, from->x.constData() + 1, from->x.size() - 1),
              "无法保留原有字距，修改已取消。", "Cannot preserve character positions. Rolled back.");
        changed = true;
    }
    if (!changed)
        return bytes;
    check(FPDFPage_GenerateContent(page.get()), "字距写入失败，修改已取消。",
          "Cannot serialize character spacing.");
    page.reset();
    return serialize(candidate.doc.get());
}
static void restoreStroke(FPDF_PAGEOBJECT target, const TextStroke& s) {
    check(FPDFTextObj_SetTextRenderMode(target, FPDF_TEXTRENDERMODE_FILL_STROKE) &&
              FPDFPageObj_SetStrokeColor(target, s.color.red(), s.color.green(), s.color.blue(),
                                         s.color.alpha()) &&
              FPDFPageObj_SetStrokeWidth(target, s.width) && FPDFPageObj_SetLineJoin(target, s.join) &&
              FPDFPageObj_SetLineCap(target, s.cap),
          "无法还原原文描边，修改已取消。", "Could not restore text stroke. Rolled back.");
}
static bool closeColor(const QColor& a, const QColor& b) {
    return qAbs(a.red() - b.red()) <= 1 && qAbs(a.green() - b.green()) <= 1 &&
           qAbs(a.blue() - b.blue()) <= 1 && qAbs(a.alpha() - b.alpha()) <= 1;
}
// One marked Form is one editable unit. Its text runs have their own CID
// font and ToUnicode. Only the formula ink is converted into vector curves.
Obj makeBlock(FPDF_DOCUMENT dest, const Composition& layout, const Change& e, FS_MATRIX& m) {
    auto ok = [](bool good) { check(good, "无法生成公式矢量对象。", "Could not create vector formula."); };
    Doc donor(FPDF_CreateNewDocument());
    auto rect = layout.box;
    Page p(FPDFPage_New(donor.get(), 0, rect.width(), rect.height()));
    ok(bool(p));
    const auto c = e.color;
    const float x = -rect.left(), y = rect.bottom();
    QString text;
    for (auto& r : layout.runs)
        text += r.text;
    Font embedded;
    if (!text.isEmpty()) {
        auto data = e.font.isEmpty() ? autoSubset({}, text) : subset(e.font, text);
        QList<uint32_t> codes;
        embedded = loadMapped(donor.get(), data, text, codes);
        ok(bool(embedded));
        int offset = 0;
        for (auto& r : layout.runs) {
            Obj obj(FPDFPageObj_CreateTextObj(donor.get(), embedded.get(), e.size));
            ok(obj && FPDFText_SetCharcodes(obj.get(), codes.constData() + offset, r.text.size()) &&
               FPDFPageObj_SetFillColor(obj.get(), c.red(), c.green(), c.blue(), c.alpha()));
            place(p.get(), obj, FPDFPage_CountObjects(p.get()),
                  {1, 0, 0, 1, float(x + r.origin.x()), float(y - r.origin.y())});
            offset += r.text.size();
        }
    }
    auto path = QTransform(1, 0, 0, -1, x, y).map(layout.math);
    if (!path.isEmpty()) {
        auto start = path.elementAt(0);
        Obj obj(FPDFPageObj_CreateNewPath(start.x, start.y));
        ok(bool(obj));
        for (int i = 1; i < path.elementCount(); ++i) {
            auto pt = path.elementAt(i);
            if (pt.isMoveTo())
                ok(FPDFPath_MoveTo(obj.get(), pt.x, pt.y));
            else if (pt.isLineTo())
                ok(FPDFPath_LineTo(obj.get(), pt.x, pt.y));
            else if (pt.isCurveTo()) {
                auto b = path.elementAt(++i), a = path.elementAt(++i);
                ok(FPDFPath_BezierTo(obj.get(), pt.x, pt.y, b.x, b.y, a.x, a.y));
            }
        }
        ok(FPDFPageObj_SetFillColor(obj.get(), c.red(), c.green(), c.blue(), c.alpha()) &&
           FPDFPath_SetDrawMode(obj.get(), FPDF_FILLMODE_WINDING, false));
        place(p.get(), obj, FPDFPage_CountObjects(p.get()), {1, 0, 0, 1, 0, 0});
    }
    ok(FPDFPage_GenerateContent(p.get()));
    p.reset();
    Handle<FPDF_XOBJECT, FPDF_CloseXObject> xo(FPDF_NewXObjectFromPage(dest, donor.get(), 0));
    ok(bool(xo));
    Obj obj(FPDF_NewFormObjectFromXObject(xo.get()));
    ok(bool(obj));
    auto tag = FPDFPageObj_AddMark(obj.get(), "StudioMath");
    auto data = encodeStyle(e.text, e.font, e.size, e.color, e.mode, e.leading);
    ok(tag &&
       FPDFPageObjMark_SetBlobParam(dest, obj.get(), tag, "StudioSource",
                                    reinterpret_cast<const unsigned char*>(data.constData()), data.size()) &&
       FPDFPageObjMark_SetFloatParam(dest, obj.get(), tag, "OriginX", x) &&
       FPDFPageObjMark_SetFloatParam(dest, obj.get(), tag, "OriginY", y));
    m.e -= m.a * x + m.c * y;
    m.f -= m.b * x + m.d * y;
    return obj;
}
} // namespace
QByteArray change(const Source& input, const Change& e) {
    Pdf pdf(input);
    pdf.editable();
    auto p = pdf.page(e.page);
    Text measure(FPDFText_LoadPage(p.get()));
    check(measure && FPDFText_CountChars(measure.get()) <= 250000 && FPDFPage_CountObjects(p.get()) <= 50000,
          "本页对象过多或无法解析文字，已禁止内容编辑。",
          "Content editing unavailable on very complex or unreadable pages.");
    auto spacing = origins(p.get(), measure.get());
    measure.reset();
    auto list = objects(p.get());
    bool adding = e.op == Op::Insert || e.op == Op::Image;
    int n = FPDFPage_CountObjects(p.get()), idx = adding ? n : e.index;
    Object old;
    if (!adding) {
        for (auto& o : list)
            if (o.index == idx)
                old = o;
        check(old.index >= 0, "目标不再存在，请重新选择。", "Select the object again.");
        if (!old.reason.isEmpty())
            throw old.reason;
    }
    auto original = adding ? nullptr : FPDFPage_GetObject(p.get(), idx);
    auto transform = toDisplay(p.get());
    auto upright = [&](double width, double height) {
        const auto back = transform.inverted();
        const auto x = back.map(QPointF(width, 0)) - back.map(QPointF());
        const auto y = back.map(QPointF(0, -height)) - back.map(QPointF());
        return FS_MATRIX{float(x.x()), float(x.y()),     float(y.x()),
                         float(y.y()), float(e.pos.x()), float(e.pos.y())};
    };
    QSizeF pts(FPDF_GetPageWidthF(p.get()), FPDF_GetPageHeightF(p.get()));
    auto pixels = pts.scaled({1200, 1200}, Qt::KeepAspectRatio).toSize().expandedTo({1, 1});
    auto before = pdf.render(e.page, pixels);
    auto expected = list;
    auto remove = [&] {
        check(FPDFPage_RemoveObject(p.get(), original), "无法移除原对象。", "Cannot remove original object.");
        FPDFPageObj_Destroy(original);
        expected.removeIf([&](const Object& o) { return o.index == idx; });
    };
    auto m = old.m;
    auto stroke = old.stroke;
    Composition layout;
    if (e.op == Op::Replace || e.op == Op::Insert) {
        auto unit = adding ? upright(1, 1) : m;
        auto horizontal = transform.map(QPointF(unit.a, unit.b)) - transform.map(QPointF());
        auto width = horizontal.x() > .001 && qAbs(horizontal.y()) < .001
                         ? (pts.width() - transform.map(e.pos).x()) / horizontal.x()
                         : 0.;
        layout = compose(e.text, e.size, e.mode, e.font, e.leading, width);
    }
    if (e.op == Op::Remove)
        remove();
    else if (e.op == Op::Transform) {
        check(e.scale >= .05 && e.scale <= 20, "缩放比例超出范围。", "Scale out of range.");
        if (old.composed)
            check(FPDFPageObj_GetMatrix(original, &m), "无法读取公式矩阵。", "Invalid formula matrix.");
        m.a *= e.scale;
        m.b *= e.scale;
        m.c *= e.scale;
        m.d *= e.scale;
        m.e += e.pos.x();
        m.f += e.pos.y();
        check(FPDFPageObj_SetMatrix(original, &m), "移动失败。", "Transform failed.");
    } else if (e.op == Op::Image) {
        auto img = e.image.convertToFormat(QImage::Format_ARGB32);
        check(!img.isNull() && qint64(img.width()) * img.height() <= 24000000 && e.width > 0,
              "图片无效或过大。", "Invalid or oversized image.");
        Handle<FPDF_BITMAP, FPDFBitmap_Destroy> bitmap(
            FPDFBitmap_CreateEx(img.width(), img.height(), FPDFBitmap_BGRA, img.bits(), img.bytesPerLine()));
        Obj obj(FPDFPageObj_NewImageObj(pdf.doc.get()));
        check(bitmap && obj && FPDFImageObj_SetBitmap(nullptr, 0, obj.get(), bitmap.get()), "嵌入图片失败。",
              "Image embedding failed.");
        m = upright(e.width, e.width * img.height() / img.width());
        place(p.get(), obj, idx, m);
        expected.append(Object{idx, FPDF_PAGEOBJ_IMAGE});
    } else {
        check((adding || old.kind == FPDF_PAGEOBJ_TEXT) && !e.text.trimmed().isEmpty() &&
                  e.text.size() <= 4096 && e.size >= .5 && e.size <= 500,
              "请输入 1 至 4096 个单行字符，字号 0.5 至 500。",
              "Use 1–4096 characters on one line and size 0.5–500.");
        if (adding)
            m = upright(1, 1);
        m.e = e.pos.x();
        m.f = e.pos.y();
        if (layout.rich) {
            auto block = makeBlock(pdf.doc.get(), layout, e, m);
            if (!adding)
                remove();
            place(p.get(), block, idx, m);
            expected.append(Object{idx, FPDF_PAGEOBJ_TEXT, e.text});
            std::sort(expected.begin(), expected.end(), [](auto& a, auto& b) { return a.index < b.index; });
            stroke.reset();
        } else {
            // Reuse unsubsetted standard font only for simple ASCII, otherwise embed
            // a real TrueType subset with explicit CID and Unicode mappings.
            bool standard = e.font.isEmpty() && !adding && !old.composed &&
                            (old.font.startsWith("Helvetica") || old.font.startsWith("Times-") ||
                             old.font.startsWith("Courier")) &&
                            std::all_of(e.text.begin(), e.text.end(),
                                        [](QChar c) { return c.unicode() >= 32 && c.unicode() < 127; });
            Font embedded;
            QList<uint32_t> codes;
            FPDF_PAGEOBJECT target = original;
            Obj created;
            if (!standard) {
                auto data = e.font.isEmpty() ? autoSubset(old.font, e.text) : subset(e.font, e.text);
                embedded = loadMapped(pdf.doc.get(), data, e.text, codes);
                check(bool(embedded), "字体嵌入失败。", "Could not embed font.");
                created.reset(FPDFPageObj_CreateTextObj(pdf.doc.get(), embedded.get(), e.size));
                target = created.get();
            }
            check(target && FPDFTextObj_SetFontSize(target, e.size) &&
                      (standard ? FPDFText_SetText(target, wide(e.text))
                                : FPDFText_SetCharcodes(target, codes.constData(), codes.size())) &&
                      FPDFPageObj_SetFillColor(target, e.color.red(), e.color.green(), e.color.blue(),
                                               e.color.alpha()),
                  "无法写入文字，请更换字体。", "Cannot write text. Try another font.");
            if (stroke) {
                // Link matching colors for faux bold. Preserve contrasting outlines.
                if (stroke->color == old.color)
                    stroke->color = e.color;
                restoreStroke(target, *stroke);
            }
            if (created) {
                if (!adding)
                    remove();
                place(p.get(), created, idx, m);
                expected.append(Object{idx, FPDF_PAGEOBJ_TEXT, e.text});
                std::sort(expected.begin(), expected.end(),
                          [](const Object& a, const Object& b) { return a.index < b.index; });
            } else {
                check(FPDFPageObj_SetMatrix(target, &m), "文字定位失败。", "Text positioning failed.");
                for (auto& o : expected)
                    if (o.index == idx)
                        o.text = e.text;
            }
        }
    }
    check(FPDFPage_GenerateContent(p.get()), "页面内容流重建失败。", "Cannot regenerate content stream.");
    p.reset();
    auto bytes = preserveSpacing(serialize(pdf.doc.get()), spacing, expected, e, old.size);
    Pdf verify({bytes});
    verify.editable();
    auto result = verify.page(e.page);
    auto actual = objects(result.get());
    check(verify.count == pdf.count && actual.size() == expected.size(), "重开后对象数量不符，修改已取消。",
          "Unexpected object count after save.");
    QRectF changed = transform.mapRect(old.box);
    bool foundTarget = e.op == Op::Remove;
    for (qsizetype j = 0; j < actual.size(); ++j) {
        auto& a = actual[j];
        auto& b = expected[j];
        // PDFium may synthesize a separating space at an object's boundary and
        // collapses consecutive U+0020 spaces into one inside FPDF_TEXTPAGE.
        // Keep interior space presence vs absence strict; exact widths checked below.
        check(a.kind == b.kind && normalizeSpaces(a.text) == normalizeSpaces(b.text),
              "重开后文字提取不符，修改已取消。请尝试另一字体。",
              "Text did not round-trip. Try a different font.");
        if (a.index == idx && e.op != Op::Remove) {
            foundTarget = true;
            if (stroke) {
                check(a.stroke && closeColor(a.stroke->color, stroke->color) &&
                          closeColor(a.color, e.op == Op::Replace ? e.color : old.color) &&
                          qAbs(a.stroke->width - stroke->width) < .0005f && a.stroke->join == stroke->join &&
                          a.stroke->cap == stroke->cap,
                      "重开后描边或颜色发生变化，修改已取消。",
                      "Stroke or color changed after reopening. Rolled back.");
            }
            auto box = transform.mapRect(a.box);
            check(QRectF(QPointF(), pts).adjusted(-2, -2, 2, 2).contains(box),
                  "对象超出页面，请调整位置或字号。",
                  "Object extends off the page. Adjust its position or size.");
            changed = changed.united(box);
        }
    }
    check(foundTarget, "无法确认目标对象位置，修改已取消。",
          "Could not verify the target object after reopening.");
    if (e.op == Op::Insert || e.op == Op::Replace) {
        auto extracted = compact(pageText(result.get()));
        if (layout.rich) {
            for (const auto& r : layout.runs)
                check(extracted.contains(compact(r.text)), "公式旁的文字无法回读。",
                      "Prose failed extraction.");
            auto found =
                std::find_if(actual.cbegin(), actual.cend(), [&](const Object& x) { return x.index == idx; });
            check(found != actual.cend() && found->composed && found->text == e.text &&
                      qAbs(found->m.e - e.pos.x()) + qAbs(found->m.f - e.pos.y()) < .03,
                  "重开后公式源文或定位不符。", "Formula source or placement changed.");
        } else {
            check(extracted.contains(compact(e.text)), "新文字无法从页面提取，修改已取消。",
                  "New text failed extraction.");
            verifyConsecutiveSpaces(result.get(), idx, e.text, e.size);
        }
    }
    // An overlapping, independently encoded text layer can survive removal
    // of the visible object. Check the original region, not the whole page.
    if (old.kind == FPDF_PAGEOBJ_TEXT &&
        (e.op == Op::Remove || (e.op == Op::Replace && !compact(e.text).contains(compact(old.text))))) {
        Text text(FPDFText_LoadPage(result.get()));
        auto box = old.box;
        auto bounded = [&](FPDF_WCHAR* buffer, int length) {
            return FPDFText_GetBoundedText(text.get(), box.left(), box.bottom(), box.right(), box.top(),
                                           buffer, length);
        };
        int len = bounded(nullptr, 0);
        check(len >= 0 && len < 1000000, "无法核对原区域。", "Cannot verify the original region.");
        if (len) {
            QList<FPDF_WCHAR> buffer(len + 2, 0);
            bounded(buffer.data(), len + 1);
            auto contents = QString::fromUtf16(reinterpret_cast<const char16_t*>(buffer.constData()));
            check(!compact(contents).contains(compact(old.text)),
                  "该区域仍能提取旧文字，可能存在重叠文字层。已取消修改。",
                  "Old text persists in the edited area. Possible duplicate layer. Rolled back.");
        }
    }
    QImage after = verify.render(e.page, pixels);
    auto region = QTransform::fromScale(pixels.width() / pts.width(), pixels.height() / pts.height())
                      .mapRect(changed)
                      .toAlignedRect()
                      .adjusted(-5, -5, 5, 5);
    int diff = 0;
    for (int y = 0; y < after.height(); ++y) {
        const auto a = reinterpret_cast<const QRgb*>(after.constScanLine(y));
        const auto b = reinterpret_cast<const QRgb*>(before.constScanLine(y));
        for (int x = 0; x < after.width(); ++x)
            if (a[x] != b[x] && !region.contains(x, y) && ++diff > 60)
                throw tr2("编辑区域外的画面发生变化，已取消以保护排版。",
                          "Pixels outside the edit changed. Rolled back.");
    }
    return bytes;
}

QByteArray reshapeText(const Source& input, int pageIndex, int index, int splitAt, double leading) {
    Pdf pdf(input);
    pdf.editable();
    auto page = pdf.page(pageIndex);
    auto expected = objects(page.get());
    auto it =
        std::find_if(expected.cbegin(), expected.cend(), [&](const Object& o) { return o.index == index; });
    const int slot = int(it - expected.cbegin());
    const bool merging = splitAt == 0;
    const int removeCount = merging ? 2 : 1;
    check(slot + removeCount <= expected.size() && splitAt >= 0 && leading >= 0 && leading <= 1000,
          "请选中文字，合并需要相邻的后一段。", "Select a text run with a following neighbor for joining.");
    Text measure(FPDFText_LoadPage(page.get()));
    auto sourceRuns = origins(page.get(), measure.get());
    measure.reset();
    const Object first = expected[slot];
    auto get = [&](const Object& item) {
        Run r = sourceRuns.value(item.index);
        check(!item.composed && item.kind == FPDF_PAGEOBJ_TEXT && item.reason.isEmpty() && r.usable &&
                  !r.x.empty() && r.text.trimmed() == item.text.trimmed() && r.text.size() <= 4096,
              "当前对象的字形与文字无法逐一对应。", "Each character needs a distinct glyph position.");
        return r;
    };
    const auto m = first.m;
    auto run = get(first);
    auto secondMatrix = m;
    Run second;
    QRectF changed = first.box;
    if (merging) {
        const auto& next = expected[slot + 1];
        const auto n = next.m;
        auto nextRun = get(next);
        auto family = [](QString s) { return s.size() > 7 && s[6] == '+' ? s.mid(7) : s; };
        check(next.index == index + 1 && family(next.font) == family(first.font) &&
                  next.color == first.color && next.stroke == first.stroke &&
                  qAbs(next.size - first.size) < .001 &&
                  qAbs(n.a - m.a) + qAbs(n.b - m.b) + qAbs(n.c - m.c) + qAbs(n.d - m.d) < .0001,
              "仅能合并内容流中连续、字体和样式一致的对象。",
              "Join consecutive runs with matching font and style.");
        const auto relative = QTransform(m.a, m.b, m.c, m.d, m.e, m.f).inverted().map(QPointF(n.e, n.f));
        double gap = relative.x() - run.x.last();
        check(qAbs(relative.y()) < .02 && gap > .1 * first.size && gap < 1.65 * first.size &&
                  run.text.size() + nextRun.text.size() <= 4096,
              "这两段不在同一行、间距过大或存在重叠。",
              "Runs must be adjacent, ordered and on the same baseline.");
        run.text += nextRun.text;
        for (float x : nextRun.x)
            run.x.append(x + relative.x());
        changed = changed.united(next.box);
    } else {
        check(splitAt < run.text.size() && run.text == first.text &&
                  !run.text.left(splitAt).trimmed().isEmpty() && !run.text.mid(splitAt).trimmed().isEmpty() &&
                  (leading == 0 || leading >= first.size),
              "请在两个有效字符之间拆分。换行时行距至少为一个字号。",
              "Choose an interior split. Line spacing must be at least one em.");
        second.text = run.text.mid(splitAt);
        const float start = run.x[splitAt];
        for (float x : run.x.mid(splitAt))
            second.x.append(x - start);
        secondMatrix.e += leading > 0 ? -m.c * leading : m.a * start;
        secondMatrix.f += leading > 0 ? -m.d * leading : m.b * start;
        run.text.truncate(splitAt);
        run.x.resize(splitAt);
    }
    const auto display = toDisplay(page.get());
    const QSizeF size(FPDF_GetPageWidthF(page.get()), FPDF_GetPageHeightF(page.get()));
    const auto raster = size.scaled({1600, 1600}, Qt::KeepAspectRatio).toSize().expandedTo({1, 1});
    const auto before = pdf.render(pageIndex, raster);
    const auto all = run.text + second.text;
    QList<uint32_t> codes;
    Font embedded;
    auto font = FPDFTextObj_GetFont(FPDFPage_GetObject(page.get(), index));
    if (!(first.font.startsWith("Helvetica") || first.font.startsWith("Times-") ||
          first.font.startsWith("Courier")) ||
        !std::all_of(all.cbegin(), all.cend(),
                     [](QChar c) { return c.unicode() >= 32 && c.unicode() < 127; })) {
        auto bytes = autoSubset(first.font, all);
        embedded = loadMapped(pdf.doc.get(), bytes, all, codes);
        font = embedded.get();
    }
    check(font, "字体无法加载。", "Could not load the font.");
    auto make = [&](const Run& part, int offset) {
        Obj obj(FPDFPageObj_CreateTextObj(pdf.doc.get(), font, first.size));
        auto color = first.color;
        check(
            obj &&
                (codes.isEmpty()
                     ? FPDFText_SetText(obj.get(), wide(part.text))
                     : FPDFText_SetCharcodes(obj.get(), codes.constData() + offset, part.text.size())) &&
                (part.x.size() == 1 ||
                 FPDFText_SetPositions(obj.get(), part.x.constData() + 1, part.x.size() - 1)) &&
                FPDFPageObj_SetFillColor(obj.get(), color.red(), color.green(), color.blue(), color.alpha()),
            "无法重建文字或字距。", "Could not reconstruct glyphs or spacing.");
        if (first.stroke)
            restoreStroke(obj.get(), *first.stroke);
        return obj;
    };
    auto a = make(run, 0);
    Obj b;
    if (!merging)
        b = make(second, splitAt);
    for (int k = removeCount - 1; k >= 0; --k) {
        auto obj = FPDFPage_GetObject(page.get(), index + k);
        check(FPDFPage_RemoveObject(page.get(), obj), "原文移除失败。", "Could not remove old text.");
        FPDFPageObj_Destroy(obj);
        expected.removeAt(slot + k);
    }
    place(page.get(), a, index, m);
    expected.insert(slot, Object{-1, FPDF_PAGEOBJ_TEXT, run.text});
    if (!merging) {
        place(page.get(), b, index + 1, secondMatrix);
        expected.insert(slot + 1, Object{-2, FPDF_PAGEOBJ_TEXT, second.text});
    }
    check(FPDFPage_GenerateContent(page.get()), "内容流重建失败。", "Could not regenerate the page.");
    page.reset();
    auto bytes = preserveSpacing(serialize(pdf.doc.get()), sourceRuns, expected,
                                 {Op::Transform, pageIndex, index}, first.size);
    Pdf saved({bytes});
    saved.editable();
    auto reopened = saved.page(pageIndex);
    auto actual = objects(reopened.get());
    Text text(FPDFText_LoadPage(reopened.get()));
    auto savedRuns = origins(reopened.get(), text.get());
    check(actual.size() == expected.size() && saved.count == pdf.count, "对象数量变化异常。",
          "Unexpected object count.");
    for (int k = 0; k < actual.size(); ++k) {
        const auto& item = actual[k];
        check(item.kind == expected[k].kind && item.text.trimmed() == expected[k].text.trimmed(),
              "重新提取的文字不一致，已回滚。", "Extracted text changed. Rolled back.");
        if (expected[k].index >= 0)
            continue;
        const auto& wanted = k == slot ? run : second;
        const auto& matrix = k == slot ? m : secondMatrix;
        const auto found = savedRuns.value(item.index);
        check(item.reason.isEmpty() && found.usable && found.x.size() == wanted.x.size() &&
                  closeColor(item.color, first.color) && item.stroke == first.stroke &&
                  qAbs(item.m.e - matrix.e) + qAbs(item.m.f - matrix.f) < .02 &&
                  QRectF({}, size).adjusted(-2, -2, 2, 2).contains(display.mapRect(item.box)),
              "重开后文字样式或位置异常，已回滚。", "Style or placement changed. Rolled back.");
        for (int i = 0; i < found.x.size(); ++i)
            check(qAbs(found.x[i] - wanted.x[i]) < .02, "字距变化异常，已回滚。",
                  "Spacing changed. Rolled back.");
        if (k != slot && leading > 0) {
            for (int j = 0; j < actual.size(); ++j)
                check(j == k || actual[j].kind != FPDF_PAGEOBJ_TEXT || !item.box.intersects(actual[j].box),
                      "换行将与其他文字相交，请调整行距。", "New line overlaps other text. Adjust spacing.");
        }
        changed = changed.united(item.box);
    }
    const auto after = saved.render(pageIndex, raster);
    auto rect = QTransform::fromScale(raster.width() / size.width(), raster.height() / size.height())
                    .mapRect(display.mapRect(changed))
                    .toAlignedRect()
                    .adjusted(-4, -4, 4, 4);
    int external = 0, inside = 0, ink = 0;
    for (int y = 0; y < before.height(); ++y) {
        auto p = reinterpret_cast<const QRgb*>(before.constScanLine(y));
        auto q = reinterpret_cast<const QRgb*>(after.constScanLine(y));
        for (int x = 0; x < before.width(); ++x) {
            if (!rect.contains(x, y)) {
                external += p[x] != q[x];
                continue;
            }
            ink += p[x] != qRgb(255, 255, 255);
            inside += qAbs(qGray(p[x]) - qGray(q[x])) > 24;
        }
    }
    check(external <= 60 && (leading > 0 || inside <= qMax(24, ink / 16)),
          "视觉校验未通过，已取消以保护原排版。", "Visual verification failed. Change discarded.");
    return bytes;
}

// A single subset per OCR page keeps repeated words from duplicating font files.
// Text uses PDF rendering mode 3. Only the original scan paints visible pixels.
void addSearchLayer(FPDF_DOCUMENT layers, FPDF_PAGE source, int index, const QList<RecognizedLine>& lines) {
    Page page(FPDFPage_New(layers, index, FPDF_GetPageWidthF(source), FPDF_GetPageHeightF(source)));
    check(bool(page), "无法创建识别图层。", "Cannot create OCR layer.");
    FS_RECTF crop{};
    check(FPDF_GetPageBoundingBox(source, &crop), "页面裁剪范围无效。", "Invalid page bounds.");
    FPDFPage_SetMediaBox(page.get(), crop.left, crop.bottom, crop.right, crop.top);
    auto back = toDisplay(source).inverted();
    QString alphabet;
    QSet<QChar> unique;
    for (const auto& line : lines)
        for (auto ch : line.text) {
            if (!unique.contains(ch))
                alphabet.append(ch);
            unique.insert(ch);
        }
    check(!alphabet.isEmpty() && alphabet.size() < 64000, "识别结果为空或字符集过大。",
          "Empty or oversized OCR alphabet.");
    QList<uint32_t> ids;
    auto ttf = autoSubset({}, alphabet);
    auto font = loadMapped(layers, ttf, alphabet, ids);
    check(bool(font), "OCR 字体嵌入失败。", "Could not embed the searchable font.");
    QHash<QChar, uint32_t> map;
    for (int k = 0; k < alphabet.size(); ++k)
        map[alphabet[k]] = ids[k];
    for (const auto& line : lines) {
        QList<uint32_t> codes;
        for (QChar ch : line.text)
            codes.append(map.value(ch));
        Obj obj(FPDFPageObj_CreateTextObj(layers, font.get(), 1.f));
        check(obj && FPDFText_SetCharcodes(obj.get(), codes.constData(), codes.size()) &&
                  FPDFTextObj_SetTextRenderMode(obj.get(), FPDF_TEXTRENDERMODE_INVISIBLE),
              "隐藏文字层生成失败。", "Search layer creation failed.");
        const auto box = bounds(obj.get());
        check(box.width() > 0 && box.height() > 0 && line.box.isValid(), "识别文字位置无效。",
              "Invalid OCR text position.");
        auto sx = line.box.width() / box.width(), sy = line.box.height() / box.height();
        QPointF origin =
            back.map(QPointF(line.box.left() - box.left() * sx, line.box.bottom() + box.top() * sy));
        QPointF x = back.map(QPointF(sx, 0)) - back.map(QPointF());
        QPointF y = back.map(QPointF(0, -sy)) - back.map(QPointF());
        place(page.get(), obj, FPDFPage_CountObjects(page.get()),
              {float(x.x()), float(x.y()), float(y.x()), float(y.y()), float(origin.x()), float(origin.y())});
    }
    check(FPDFPage_GenerateContent(page.get()), "文字层写入失败。", "Could not write searchable text.");
}
} // namespace studio
