#include "features.h"
#include <QSet>
#include <cmath>
namespace studio {
Info inspect(const Pdf& pdf) {
    Info info;
    auto d = pdf.doc.get();
    if (pdf.signedFile)
        info.readOnly = tr2("已签名 · 只读（未验证签名）", "Signed · read only (not verified)");
    else if (pdf.encrypted)
        info.readOnly = tr2("已加密 · 只读", "Encrypted · read only");
    else if (pdf.restricted)
        info.readOnly = tr2("交叉引用异常 · 只读", "Repaired cross-reference · read only");
    info.copy = !pdf.encrypted || (FPDF_GetDocPermissions(d) & 16);
    for (int i = 0; i < pdf.count; ++i) {
        FS_SIZEF sz{};
        check(FPDF_GetPageSizeByIndexF(d, i, &sz) && sz.width > 0 && sz.height > 0 && sz.width < 100000 &&
                  sz.height < 100000,
              "文件中有无法读取或尺寸异常的页面。", "Unreadable page or invalid page dimensions.");
        info.sizes.append({sz.width, sz.height});
    }
    QSet<FPDF_BOOKMARK> visited;
    auto walk = [&](auto&& self, FPDF_BOOKMARK parent, int level) -> void {
        if (level > 32)
            return;
        for (auto b = FPDFBookmark_GetFirstChild(d, parent); b; b = FPDFBookmark_GetNextSibling(d, b)) {
            if (visited.contains(b) || visited.size() >= 5000)
                return;
            visited.insert(b);
            auto dest = FPDFBookmark_GetDest(d, b);
            auto act = FPDFBookmark_GetAction(b);
            if (!dest && act && FPDFAction_GetType(act) == PDFACTION_GOTO)
                dest = FPDFAction_GetDest(d, act);
            auto n = FPDFBookmark_GetTitle(b, nullptr, 0);
            if (n > 2 && n < 65536) {
                QList<FPDF_WCHAR> v(n / 2 + 1);
                FPDFBookmark_GetTitle(b, v.data(), n);
                info.outline.append(
                    {dest ? FPDFDest_GetDestPageIndex(d, dest) : -1, level,
                     QString::fromUtf16(reinterpret_cast<const char16_t*>(v.constData()), n / 2 - 1)});
            }
            self(self, b, level + 1);
        }
    };
    walk(walk, nullptr, 0);
    return info;
}
// Only the target rectangle is rasterized. Use a disposable PDFium document:
// neither temporary visibility flags nor the isolated object enter file history.
Interaction isolate(const Source& source, int page, QSize pixels, int index, QRectF displayRect,
                    bool annotation) {
    Pdf pdf(source);
    auto sheet = pdf.page(page);
    auto p = sheet.get();
    double sx = pixels.width() / FPDF_GetPageWidthF(p), sy = pixels.height() / FPDF_GetPageHeightF(p);
    QRect tile = QTransform::fromScale(sx, sy)
                     .mapRect(displayRect.adjusted(-5, -5, 5, 5))
                     .toAlignedRect()
                     .intersected(QRect({}, pixels));
    if (tile.isEmpty() || tile.size().width() * qint64(tile.height()) > 9500000)
        return {};
    auto renderTile = [&](bool transparent) {
        QImage image(tile.size(), transparent ? QImage::Format_ARGB32 : QImage::Format_RGB32);
        check(!image.isNull(), "预览内存不足。", "Preview allocation failed.");
        image.fill(transparent ? Qt::transparent : Qt::white);
        Handle<FPDF_BITMAP, FPDFBitmap_Destroy> bitmap(
            FPDFBitmap_CreateEx(tile.width(), tile.height(), transparent ? FPDFBitmap_BGRA : FPDFBitmap_BGRx,
                                image.bits(), image.bytesPerLine()));
        check(bool(bitmap), "无法创建预览。", "Preview unavailable.");
        FPDF_RenderPageBitmap(bitmap.get(), p, -tile.left(), -tile.top(), pixels.width(), pixels.height(), 0,
                              FPDF_ANNOT);
        return image;
    };
    Annot mark(annotation ? FPDFPage_GetAnnot(p, index) : nullptr);
    auto obj = annotation ? nullptr : FPDFPage_GetObject(p, index);
    int flags = mark ? FPDFAnnot_GetFlags(mark.get()) : 0;
    if (annotation ? (!mark || !FPDFAnnot_SetFlags(mark.get(), flags | FPDF_ANNOT_FLAG_HIDDEN))
                   : (!obj || !FPDFPageObj_SetIsActive(obj, false)))
        return {};
    Interaction layer;
    layer.area = {tile.x() / sx, tile.y() / sy, tile.width() / sx, tile.height() / sy};
    layer.underlay = renderTile(false);
    for (int i = 0; i < FPDFPage_CountObjects(p); ++i)
        if (!FPDFPageObj_SetIsActive(FPDFPage_GetObject(p, i), !annotation && i == index))
            return {};
    for (int i = 0; i < FPDFPage_GetAnnotCount(p); ++i) {
        Annot a(FPDFPage_GetAnnot(p, i));
        if (!a || !FPDFAnnot_SetFlags(a.get(), annotation && i == index ? flags : FPDF_ANNOT_FLAG_HIDDEN))
            return {};
    }
    layer.foreground = renderTile(true);
    return layer;
}
Frame frame(const Pdf& pdf, int i, QSize pixels) {
    Frame f;
    auto p = pdf.page(i);
    f.display = toDisplay(p.get());
    f.items = objects(p.get());
    f.marks = marks(p.get());
    f.pixels = pdf.render(i, pixels);
    Text t(FPDFText_LoadPage(p.get()));
    int n = FPDFText_CountChars(t.get());
    if (n > 250000)
        return f;
    f.glyphs.reserve(qMax(n, 0));
    for (int j = 0; j < n; ++j) {
        double l = 0, r = 0, b = 0, top = 0;
        FPDFText_GetCharBox(t.get(), j, &l, &r, &b, &top);
        f.glyphs.append({FPDFText_GetUnicode(t.get(), j), f.display.mapRect(QRectF(l, b, r - l, top - b))});
    }
    return f;
}
QList<Hit> search(const Pdf& pdf, int start, int end, const QString& word, int cap) {
    QList<Hit> hits;
    if (word.isEmpty())
        return hits;
    for (int i = start; i < qMin(end, pdf.count) && hits.size() < cap; ++i) {
        auto p = pdf.page(i);
        Text t(FPDFText_LoadPage(p.get()));
        auto transform = toDisplay(p.get());
        Handle<FPDF_SCHHANDLE, FPDFText_FindClose> handle(FPDFText_FindStart(t.get(), wide(word), 0, 0));
        while (handle && hits.size() < cap && FPDFText_FindNext(handle.get())) {
            auto index = FPDFText_GetSchResultIndex(handle.get()), len = FPDFText_GetSchCount(handle.get());
            if (index < 0 || len <= 0)
                break;
            Hit hit{i};
            for (int j = qMax(0, index - 11); j < qMin(index + len + 22, FPDFText_CountChars(t.get())); ++j) {
                char32_t ch = FPDFText_GetUnicode(t.get(), j);
                if (ch)
                    hit.context += QString::fromUcs4(&ch, 1);
            }
            hit.context = hit.context.simplified();
            int n = FPDFText_CountRects(t.get(), index, len);
            for (int j = 0; j < n; ++j) {
                double l, top, r, b;
                if (FPDFText_GetRect(t.get(), j, &l, &top, &r, &b))
                    hit.rects.append(transform.mapRect(QRectF(l, b, r - l, top - b)));
            }
            hits.append(hit);
        }
    }
    return hits;
}
} // namespace studio
