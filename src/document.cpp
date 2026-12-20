#include "document.h"
#include <cmath>
#include <QSet>
namespace studio {
Pdf::Pdf(Source s)
    : src(std::move(s)),
      doc(FPDF_LoadMemDocument64(src.bytes.constData(), src.bytes.size(), src.password.constData())) {
    if (!doc && FPDF_GetLastError() == FPDF_ERR_PASSWORD)
        throw QString("!password");
    check(bool(doc), "不是有效的 PDF，或文件已损坏。", "Invalid or damaged PDF.");
    count = FPDF_GetPageCount(doc.get());
    check(count > 0 && count <= 100000, "页数无效或超出 10 万页限制。",
          "Invalid page count or over 100,000 pages.");
    encrypted = FPDF_GetSecurityHandlerRevision(doc.get()) >= 0;
    signedFile = FPDF_GetSignatureCount(doc.get()) > 0;
    restricted = encrypted || signedFile || !FPDF_DocumentHasValidCrossReferenceTable(doc.get());
}
void Pdf::editable() const {
    check(!restricted, "加密、已签名或交叉引用损坏的文档仅供阅读。",
          "Encrypted, signed or repaired files are read-only.");
}
Page Pdf::page(int i) const {
    Page p(FPDF_LoadPage(doc.get(), i));
    check(bool(p), "页面加载失败。", "Cannot load this page.");
    return p;
}
QImage Pdf::render(int i, QSize sz, bool annots) const {
    auto p = page(i);
    check(sz.width() > 0 && sz.height() > 0 && qint64(sz.width()) * sz.height() <= 16000000,
          "页面渲染尺寸异常。", "Invalid render dimensions.");
    QImage out(sz, QImage::Format_RGB32);
    check(!out.isNull(), "渲染内存不足。", "Insufficient memory.");
    out.fill(Qt::white);
    Handle<FPDF_BITMAP, FPDFBitmap_Destroy> bitmap(
        FPDFBitmap_CreateEx(sz.width(), sz.height(), FPDFBitmap_BGRx, out.bits(), out.bytesPerLine()));
    check(bool(bitmap), "位图创建失败。", "Bitmap allocation failed.");
    FPDF_RenderPageBitmap(bitmap.get(), p.get(), 0, 0, sz.width(), sz.height(), 0, annots ? FPDF_ANNOT : 0);
    return out;
}
struct Writer : FPDF_FILEWRITE {
    QByteArray bytes;
    Writer() {
        version = 1;
        WriteBlock = [](FPDF_FILEWRITE* self, const void* data, unsigned long n) -> int {
            auto& buffer = static_cast<Writer*>(self)->bytes;
            if (buffer.size() + qint64(n) > 1024LL * 1024 * 1024)
                return 0;
            try {
                buffer.append(static_cast<const char*>(data), n);
                return 1;
            } catch (...) {
                return 0;
            }
        };
    }
};
QByteArray serialize(FPDF_DOCUMENT d) {
    Writer w;
    check(FPDF_SaveAsCopy(d, &w, FPDF_NO_INCREMENTAL) &&
              (w.bytes.endsWith("%%EOF\r\n") || w.bytes.endsWith("%%EOF\n") || w.bytes.endsWith("%%EOF")),
          "PDF 生成失败。", "Cannot serialize PDF.");
    return std::move(w.bytes);
}
QString objectText(FPDF_PAGEOBJECT o, FPDF_TEXTPAGE t) {
    auto n = FPDFTextObj_GetText(o, t, nullptr, 0);
    if (n < 2 || n > 4 * 1024 * 1024)
        return {};
    QList<FPDF_WCHAR> buf(n / 2 + 1);
    if (FPDFTextObj_GetText(o, t, buf.data(), n) != n)
        return {};
    return QString::fromUtf16(reinterpret_cast<const char16_t*>(buf.constData()), n / 2 - 1);
}
QString pageText(FPDF_PAGE p) {
    Text t(FPDFText_LoadPage(p));
    int n = FPDFText_CountChars(t.get());
    check(n >= 0 && n < 2000000, "页面文字层异常。", "Invalid text layer.");
    QList<FPDF_WCHAR> buf(n * 2 + 2);
    auto len = FPDFText_GetText(t.get(), 0, n, buf.data());
    return len > 1 ? QString::fromUtf16(reinterpret_cast<const char16_t*>(buf.constData()), len - 1)
                   : QString();
}
QRectF bounds(FPDF_PAGEOBJECT o) {
    float x, y, r, b;
    if (!FPDFPageObj_GetBounds(o, &x, &y, &r, &b))
        return {};
    return QRectF(QPointF(x, y), QPointF(r, b)).normalized();
}
// Derive the transform from PDFium itself. Handles CropBox, origin and /Rotate.
QTransform toDisplay(FPDF_PAGE p) {
    auto at = [p](int x, int y) {
        double a = 0, b = 0;
        check(FPDF_DeviceToPage(p, 0, 0, 10000, 10000, 0, x, y, &a, &b), "页面坐标无效。",
              "Invalid page coordinates.");
        return QPointF(a, b);
    };
    auto z = at(0, 0), x = (at(10000, 0) - z) / FPDF_GetPageWidthF(p),
         y = (at(0, 10000) - z) / FPDF_GetPageHeightF(p);
    return QTransform(x.x(), x.y(), y.x(), y.y(), z.x(), z.y()).inverted();
}
QList<Object> objects(FPDF_PAGE p) {
    Text t(FPDFText_LoadPage(p));
    QList<Object> result;
    QSet<FPDF_PAGEOBJECT> unmapped;
    int chars = FPDFText_CountChars(t.get());
    if (chars > 250000 || FPDFPage_CountObjects(p) > 50000)
        return result;
    for (int i = 0; i < chars; ++i)
        if (FPDFText_HasUnicodeMapError(t.get(), i) > 0)
            unmapped.insert(FPDFText_GetTextObject(t.get(), i));
    for (int i = 0; i < FPDFPage_CountObjects(p); ++i) {
        auto o = FPDFPage_GetObject(p, i);
        int type = FPDFPageObj_GetType(o);
        if (type != FPDF_PAGEOBJ_TEXT && type != FPDF_PAGEOBJ_IMAGE)
            continue;
        Object item;
        item.index = i;
        item.kind = type;
        item.box = bounds(o);
        auto& m = item.m;
        bool ok = FPDFPageObj_GetMatrix(o, &m);
        if (!ok || !std::isfinite(m.a * m.d - m.b * m.c) || std::abs(m.a * m.d - m.b * m.c) < 1e-6 ||
            FPDFClipPath_CountPaths(FPDFPageObj_GetClipPath(o)) > 0 || FPDFPageObj_CountMarks(o) > 0)
            item.reason = tr2("此对象有剪裁、标记结构或无效矩阵，已锁定。",
                              "Clipped, marked or degenerate object is locked.");
        if (type == FPDF_PAGEOBJ_TEXT) {
            item.text = objectText(o, t.get());
            auto f = FPDFTextObj_GetFont(o);
            char name[512]{};
            if (f)
                FPDFFont_GetBaseFontName(f, name, sizeof name);
            item.font = QString::fromUtf8(name);
            unsigned r = 0, g = 0, b = 0, a = 255;
            FPDFPageObj_GetFillColor(o, &r, &g, &b, &a);
            item.color = QColor(r, g, b, a);
            FPDFTextObj_GetFontSize(o, &item.size);
            if (unmapped.contains(o) || item.text.trimmed().isEmpty() ||
                item.text.contains(QChar::ReplacementCharacter) || item.text.contains(QChar(0)) ||
                item.text.contains('\n') || item.text.contains('\r') ||
                FPDFTextObj_GetTextRenderMode(o) != FPDF_TEXTRENDERMODE_FILL ||
                std::abs(m.a * m.c + m.b * m.d) > .001 * std::hypot(m.a, m.b) * std::hypot(m.c, m.d) ||
                m.a * m.d - m.b * m.c <= 0 || item.size <= 0 || item.size > 500)
                item.reason = tr2("无法可靠还原编码、描边或倾斜变换，已锁定。",
                                  "Encoding, paint mode or skew is unsupported.");
        }
        result.push_back(item);
    }
    return result;
}
} // namespace studio
