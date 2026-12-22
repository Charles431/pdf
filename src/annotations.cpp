#include "features.h"
#include "formula.h"
#include <cmath>
namespace studio {
namespace {
QString get(FPDF_ANNOTATION a, const char* key) {
    auto n = FPDFAnnot_GetStringValue(a, key, nullptr, 0);
    if (n < 2 || n > 256000)
        return {};
    QList<FPDF_WCHAR> buf(n / 2 + 1);
    FPDFAnnot_GetStringValue(a, key, buf.data(), n);
    return QString::fromUtf16(reinterpret_cast<const char16_t*>(buf.constData()), n / 2 - 1);
}
bool supported(int type) {
    switch (type) {
    case FPDF_ANNOT_FREETEXT:
    case FPDF_ANNOT_TEXT:
    case FPDF_ANNOT_INK:
    case FPDF_ANNOT_SQUARE:
    case FPDF_ANNOT_CIRCLE:
    case FPDF_ANNOT_HIGHLIGHT:
    case FPDF_ANNOT_UNDERLINE:
    case FPDF_ANNOT_STRIKEOUT:
        return true;
    default:
        return false;
    }
}
} // namespace
QList<Mark> marks(FPDF_PAGE p) {
    QList<Mark> list;
    for (int i = 0; i < FPDFPage_GetAnnotCount(p); ++i) {
        Annot a(FPDFPage_GetAnnot(p, i));
        int type = FPDFAnnot_GetSubtype(a.get());
        if (!supported(type))
            continue;
        FS_RECTF r;
        if (!FPDFAnnot_GetRect(a.get(), &r))
            continue;
        Mark m{i, type, QRectF(QPointF(r.left, r.bottom), QPointF(r.right, r.top)).normalized()};
        m.note = get(a.get(), "Contents");
        unsigned red = 255, g = 180, b = 0, alpha = 255;
        FPDFAnnot_GetColor(a.get(), FPDFANNOT_COLORTYPE_Color, &red, &g, &b, &alpha);
        m.color = QColor(red, g, b, alpha);
        m.arrow = get(a.get(), "PSArrow") == "1";
        m.owned = get(a.get(), "PSOwner") == "PDFStudio1";
        // GetColor can return false once PDFium has built an appearance.
        auto ink = QColor(get(a.get(), "PSColor"));
        if (m.owned && ink.isValid())
            m.color = ink;
        if (type == FPDF_ANNOT_FREETEXT) {
            Object block;
            if (!m.owned || !decodeStyle(get(a.get(), "PSStyle").toLatin1(), block))
                continue;
            m.note = block.text;
            m.color = block.color;
            m.font = block.font;
            m.size = block.size;
            m.mode = block.mode;
            m.leading = block.leading;
            m.anchor = {get(a.get(), "PSX").toDouble(), get(a.get(), "PSY").toDouble()};
        }
        list.append(m);
    }
    return list;
}
QByteArray annotate(const Source& src, int page, const Mark& m, bool erase) {
    Pdf pdf(src);
    pdf.editable();
    auto p = pdf.page(page);
    auto n = FPDFPage_GetAnnotCount(p.get());
    bool existing = m.index >= 0;
    check(supported(m.type) && (!erase || existing), "不支持这种批注。", "Unsupported annotation.");
    Annot a(existing ? FPDFPage_GetAnnot(p.get(), m.index) : FPDFPage_CreateAnnot(p.get(), m.type));
    check(a && FPDFAnnot_GetSubtype(a.get()) == m.type &&
              !(FPDFAnnot_GetFlags(a.get()) & (FPDF_ANNOT_FLAG_LOCKED | FPDF_ANNOT_FLAG_READONLY | (1 << 9))),
          "批注被锁定或无法创建。", "Annotation locked or unavailable.");
    auto ok = [](bool b) { check(b, "写入批注失败。", "Cannot write annotation."); };
    if (existing && m.type == FPDF_ANNOT_FREETEXT)
        ok(get(a.get(), "PSOwner") == "PDFStudio1");
    if (erase) {
        a.reset();
        ok(FPDFPage_RemoveAnnot(p.get(), m.index));
        --n;
    } else if (m.type == FPDF_ANNOT_FREETEXT) {
        if (!existing)
            ++n;
        auto view = toDisplay(p.get());
        auto at = view.map(m.anchor);
        auto layout =
            compose(m.note, m.size, m.mode, m.font, m.leading, FPDF_GetPageWidthF(p.get()) - at.x());
        auto pageRect = QRectF(0, 0, FPDF_GetPageWidthF(p.get()), FPDF_GetPageHeightF(p.get()));
        auto local = layout.box.translated(at);
        check(pageRect.adjusted(-2, -2, 2, 2).contains(local), "文本框超出页面。", "Text box outside page.");
        auto box = view.inverted().mapRect(local);
        FS_RECTF r{float(box.left()), float(box.bottom()), float(box.right()), float(box.top())};
        auto path = view.inverted().map(layout.outlines().translated(at));
        auto stream = pathStream(path, m.color);
        if (existing)
            ok(FPDFAnnot_SetAP(a.get(), FPDF_ANNOT_APPEARANCEMODE_NORMAL, nullptr));
        ok(FPDFAnnot_SetRect(a.get(), &r));
        ok(FPDFAnnot_SetFlags(a.get(), FPDF_ANNOT_FLAG_PRINT));
        ok(FPDFAnnot_SetColor(a.get(), FPDFANNOT_COLORTYPE_Color, m.color.red(), m.color.green(),
                              m.color.blue(), m.color.alpha()));
        auto put = [&](const char* key, QString value) {
            ok(FPDFAnnot_SetStringValue(a.get(), key, wide(value)));
        };
        put("PSOwner", "PDFStudio1");
        put("PSStyle", QString::fromLatin1(encodeStyle(m.note, m.font, m.size, m.color, m.mode, m.leading)));
        put("PSX", QString::number(m.anchor.x(), 'f', 5));
        put("PSY", QString::number(m.anchor.y(), 'f', 5));
        put("DA", QString("/Helv %1 Tf %2 %3 %4 rg")
                      .arg(m.size)
                      .arg(m.color.redF())
                      .arg(m.color.greenF())
                      .arg(m.color.blueF()));
        put("Contents", m.note);
        ok(FPDFAnnot_SetAP(a.get(), FPDF_ANNOT_APPEARANCEMODE_NORMAL, wide(stream)));
    } else {
        if (!existing) {
            ++n;
            auto box = m.box.normalized();
            if (m.type == FPDF_ANNOT_INK) {
                auto points = m.stroke;
                ok(points.size() >= 2 && points.size() <= 40000);
                if (m.arrow) {
                    auto start = points.front(), tip = points.back();
                    auto direction = QLineF(start, tip);
                    ok(direction.length() > 2);
                    auto v = (start - tip) / direction.length() * qMin(14., direction.length() * .32);
                    auto wing = QPointF(-v.y(), v.x()) * .45;
                    points = {start, tip, tip + v + wing, tip, tip + v - wing};
                    ok(FPDFAnnot_SetStringValue(a.get(), "PSArrow", wide("1")));
                }
                box = points.boundingRect().adjusted(-3, -3, 3, 3);
                QList<FS_POINTF> pts;
                for (auto pt : points)
                    pts.append({float(pt.x()), float(pt.y())});
                ok(FPDFAnnot_AddInkStroke(a.get(), pts.constData(), pts.size()) >= 0);
            }
            FS_RECTF rect{float(box.left()), float(box.bottom()), float(box.right()), float(box.top())};
            ok(box.width() > .1 && box.height() > .1 && FPDFAnnot_SetRect(a.get(), &rect));
            if (FPDFAnnot_HasAttachmentPoints(a.get())) {
                FS_QUADPOINTSF quad{rect.left, rect.top,    rect.right, rect.top,
                                    rect.left, rect.bottom, rect.right, rect.bottom};
                ok(FPDFAnnot_AppendAttachmentPoints(a.get(), &quad));
            }
            if (m.type == FPDF_ANNOT_CIRCLE || m.type == FPDF_ANNOT_SQUARE || m.type == FPDF_ANNOT_INK)
                ok(FPDFAnnot_SetBorder(a.get(), 0, 0, 2));
            ok(FPDFAnnot_SetFlags(a.get(), FPDF_ANNOT_FLAG_PRINT));
            ok(FPDFAnnot_SetStringValue(a.get(), "PSOwner", wide("PDFStudio1")));
        } else if (FPDFAnnot_HasKey(a.get(), "AP")) {
            check(get(a.get(), "PSOwner") == "PDFStudio1", "外部批注带有自定义外观，无法安全修改。",
                  "Cannot replace a third-party custom appearance.");
            ok(FPDFAnnot_SetAP(a.get(), FPDF_ANNOT_APPEARANCEMODE_NORMAL, nullptr));
        }
        if (existing && m.box.isValid()) {
            FS_RECTF r{};
            ok(FPDFAnnot_GetRect(a.get(), &r));
            double dx = m.box.left() - r.left, dy = m.box.top() - r.bottom;
            if (qAbs(dx) + qAbs(dy) > .0001) {
                check(get(a.get(), "PSOwner") == "PDFStudio1", "仅可移动本软件创建的批注。",
                      "Move annotations created in PDF Studio.");
                auto shown = toDisplay(p.get()).mapRect(m.box);
                check(QRectF(0, 0, FPDF_GetPageWidthF(p.get()), FPDF_GetPageHeightF(p.get()))
                          .adjusted(-2, -2, 2, 2)
                          .contains(shown),
                      "批注超出页面。", "Markup outside page.");
                r.left += dx;
                r.right += dx;
                r.top += dy;
                r.bottom += dy;
                ok(FPDFAnnot_SetRect(a.get(), &r));
                if (FPDFAnnot_HasAttachmentPoints(a.get())) {
                    FS_QUADPOINTSF q{r.left, r.top, r.right, r.top, r.left, r.bottom, r.right, r.bottom};
                    ok(FPDFAnnot_CountAttachmentPoints(a.get()) == 1 &&
                       FPDFAnnot_SetAttachmentPoints(a.get(), 0, &q));
                }
                if (m.type == FPDF_ANNOT_INK) {
                    auto count = FPDFAnnot_GetInkListPath(a.get(), 0, nullptr, 0);
                    ok(FPDFAnnot_GetInkListCount(a.get()) == 1 && count >= 2 && count <= 40000);
                    QList<FS_POINTF> points(count);
                    ok(FPDFAnnot_GetInkListPath(a.get(), 0, points.data(), count) == count);
                    for (auto& point : points) {
                        point.x += dx;
                        point.y += dy;
                    }
                    ok(FPDFAnnot_RemoveInkList(a.get()) &&
                       FPDFAnnot_AddInkStroke(a.get(), points.constData(), count) >= 0);
                }
            }
        }
        ok(FPDFAnnot_SetColor(a.get(), FPDFANNOT_COLORTYPE_Color, m.color.red(), m.color.green(),
                              m.color.blue(), m.color.alpha()));
        ok(FPDFAnnot_SetStringValue(a.get(), "Contents", wide(m.note)));
        if (get(a.get(), "PSOwner") == "PDFStudio1")
            ok(FPDFAnnot_SetStringValue(a.get(), "PSColor", wide(m.color.name(QColor::HexArgb))));
    }
    a.reset();
    p.reset();
    auto bytes = serialize(pdf.doc.get());
    Pdf verify({bytes});
    auto vp = verify.page(page);
    ok(FPDFPage_GetAnnotCount(vp.get()) == n);
    if (!erase) {
        Annot saved(FPDFPage_GetAnnot(vp.get(), existing ? m.index : n - 1));
        ok(saved && get(saved.get(), "Contents") == m.note && FPDFAnnot_GetSubtype(saved.get()) == m.type);
    }
    if (!erase && m.type == FPDF_ANNOT_FREETEXT) {
        auto saved = marks(vp.get());
        auto it = std::find_if(saved.cbegin(), saved.cend(),
                               [&](const Mark& item) { return item.index == (existing ? m.index : n - 1); });
        ok(it != saved.cend() && it->note == m.note && it->mode == m.mode);
        Annot ann(FPDFPage_GetAnnot(vp.get(), it->index));
        ok(FPDFAnnot_HasKey(ann.get(), "AP") && (FPDFAnnot_GetFlags(ann.get()) & FPDF_ANNOT_FLAG_PRINT));
    }
    return bytes;
}
} // namespace studio
