#include "document.h"
#include <QDir>
#include <QFile>
#include <QHash>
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
    bool latin = text.toLatin1() == text && !text.contains('?');
    if (latin && name.contains("times"))
        return "times";
    if (latin && name.contains("courier"))
        return "cour";
    if (latin && (name.contains("arial") || name.contains("helvetica")))
        return name.contains("bold") ? "arialbd" : "arial";
    for (QString f : {"simsun", "simhei", "simkai", "simfang", "msyh"})
        if (name.contains(f))
            return f;
    return name.contains("bold") ? "Dengb" : "Deng";
}
void place(FPDF_PAGE p, Obj& obj, int index, const FS_MATRIX& m) {
    check(obj && FPDFPageObj_SetMatrix(obj.get(), &m), "无法设置对象位置。", "Cannot position object.");
    // PDFium adopts the pointer on entry, including the failure path.
    check(FPDFPage_InsertObjectAtIndex(p, obj.release(), index), "无法插入对象。", "Cannot insert object.");
}
QString compact(QString s) {
    return s.simplified().remove(' ');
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
    if (e.op == Op::Remove)
        remove();
    else if (e.op == Op::Transform) {
        check(e.scale >= .05 && e.scale <= 20, "缩放比例超出范围。", "Scale out of range.");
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
        // Reuse unsubsetted standard font only for simple ASCII, otherwise embed
        // a real TrueType subset with explicit CID and Unicode mappings.
        bool standard = e.font.isEmpty() && !adding &&
                        (old.font.startsWith("Helvetica") || old.font.startsWith("Times-") ||
                         old.font.startsWith("Courier")) &&
                        std::all_of(e.text.begin(), e.text.end(),
                                    [](QChar c) { return c.unicode() >= 32 && c.unicode() < 127; });
        Font embedded;
        QList<uint32_t> codes;
        FPDF_PAGEOBJECT target = original;
        Obj created;
        if (!standard) {
            auto data = subset(e.font.isEmpty() ? matchedFont(old.font, e.text) : e.font, e.text);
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
        // PDFium may synthesize a separating space at an object's boundary
        // when the neighbouring object's distance changes. Keep interior spaces exact.
        check(a.kind == b.kind && a.text.trimmed() == b.text.trimmed(),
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
        check(compact(pageText(result.get())).contains(compact(e.text)), "新文字无法从页面提取，修改已取消。",
              "New text failed extraction.");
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
} // namespace studio
