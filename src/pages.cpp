#include "features.h"
#include <QRegularExpression>
namespace studio {
QList<int> parseRange(const QString& s, int count) {
    QList<int> result;
    for (auto part : s.split(QRegularExpression("[,，]"))) {
        auto range = part.trimmed().split('-');
        int a = range.first().toInt(), b = range.last().toInt();
        check(range.size() <= 2 && a > 0 && a <= b && b <= count && result.size() + b - a < 100000,
              "页码范围无效，例如 1,3-5。", "Invalid range. Example 1,3-5.");
        for (int i = a; i <= b; ++i)
            result << i - 1;
    }
    return result;
}
QByteArray blank() {
    Doc d(FPDF_CreateNewDocument());
    Page p(FPDFPage_New(d.get(), 0, 595.28, 841.89));
    check(d && p, "无法创建文档。", "Cannot create PDF.");
    p.reset();
    return serialize(d.get());
}
QByteArray pages(const Source& src, const Pages& e) {
    Pdf pdf(src);
    pdf.editable();
    auto d = pdf.doc.get();
    Doc dest;
    int count = pdf.count;
    check(e.at >= 0 && e.at <= count, "页码无效。", "Invalid page.");
    bool ok = true;
    switch (e.op) {
    case PageOp::Remove:
        check(count > 1 && e.at < count, "不能删除最后一页。", "Cannot delete the only page.");
        FPDFPage_Delete(d, e.at);
        --count;
        break;
    case PageOp::Blank: {
        auto p = pdf.page(qMin(e.at, count - 1));
        auto w = FPDF_GetPageWidthF(p.get()), h = FPDF_GetPageHeightF(p.get());
        p.reset();
        Page fresh(FPDFPage_New(d, e.at, w, h));
        ok = bool(fresh);
        ++count;
        break;
    }
    case PageOp::Rotate: {
        auto p = pdf.page(e.at);
        FPDFPage_SetRotation(p.get(), (FPDFPage_GetRotation(p.get()) + e.target + 4) % 4);
        break;
    }
    case PageOp::Move:
        ok = FPDF_MovePages(d, &e.at, 1, e.target);
        break;
    case PageOp::Import: {
        Pdf other(e.other);
        other.editable();
        ok = FPDF_ImportPagesByIndex(d, other.doc.get(), nullptr, 0, e.at);
        count += other.count;
        break;
    }
    case PageOp::Extract:
        dest.reset(FPDF_CreateNewDocument());
        count = e.indices.size();
        ok = count > 0 && dest && FPDF_ImportPagesByIndex(dest.get(), d, e.indices.constData(), count, 0);
        break;
    }
    check(ok, "页面操作失败，原文档未改动。", "Page operation failed.");
    auto bytes = serialize(dest ? dest.get() : d);
    Pdf restored({bytes});
    check(restored.count == count, "页数校验失败。", "Page count mismatch.");
    return bytes;
}
} // namespace studio
