#include "window.h"
#include <QPrintDialog>
#include <QPrinter>
#include <cmath>

namespace studio {
namespace {
QImage printPage(const Source& src, int index, bool preview) {
    auto& pdf = cached(src);
    auto rights = FPDF_GetDocPermissions(pdf.doc.get());
    check(!pdf.encrypted || (rights & 4), "此文件限制打印。", "Printing is restricted.");
    auto page = pdf.page(index);
    QSizeF size(FPDF_GetPageWidthF(page.get()), FPDF_GetPageHeightF(page.get()));
    int dpi = preview || (pdf.encrypted && !(rights & 2048)) ? 150 : 300;
    double scale = std::min({dpi / 72., std::sqrt(15000000. / (size.width() * size.height())),
                             14000. / qMax(size.width(), size.height())});
    return pdf.render(index, (size * scale).toSize().expandedTo({1, 1}), true, true);
}
} // namespace

void Studio::printPreview() {
    auto v = ready();
    if (!v)
        return;
    if ((editor && editor->modified()) ||
        (inspector->isVisible() && (creating || draftValues != propertyValues()))) {
        message(tr2("请先应用编辑再打印。", "Apply your changes before printing."));
        return;
    }
    auto src = v->rev().src;
    int total = v->count();
    QDialog dialog(this);
    dialog.setObjectName("printWindow");
    dialog.setWindowTitle(tr2("打印预览", "Print preview"));
    dialog.resize(780, 740);
    auto layout = new QVBoxLayout(&dialog);
    auto controls = new QHBoxLayout;
    layout->addLayout(controls);
    auto number = new QSpinBox;
    number->setRange(1, total);
    number->setValue(v->page + 1);
    number->setSuffix(QString(" / %1").arg(total));
    controls->addWidget(number);
    auto help = new QLabel(tr2("按可打印区域等比缩放 · 包含可打印批注",
                               "Fit to printable area · Includes printable annotations"));
    controls->addWidget(help);
    controls->addStretch();
    auto send = new QPushButton(tr2("打印…", "Print…"));
    send->setObjectName("accent");
    auto close = new QPushButton(tr2("关闭", "Close"));
    controls->addWidget(send);
    controls->addWidget(close);
    auto image = new QLabel;
    image->setObjectName("paperPreview");
    image->setAlignment(Qt::AlignCenter);
    image->setStyleSheet("background:#354251;color:white;padding:10px;");
    image->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    layout->addWidget(image, 1);
    connect(close, &QPushButton::clicked, &dialog, &QDialog::reject);
    auto load = [=](int n) {
        send->setEnabled(false);
        image->setText(tr2("正在生成预览…", "Preparing preview…"));
        job(
            image, [=] { return printPage(src, n - 1, true); },
            [=](QImage sheet, QString err) {
                if (number->value() != n)
                    return;
                if (!err.isEmpty()) {
                    image->setText(err);
                    return;
                }
                auto ratio = image->devicePixelRatioF();
                auto pix = QPixmap::fromImage(sheet.scaled((image->size() - QSize(30, 30)) * ratio,
                                                           Qt::KeepAspectRatio, Qt::SmoothTransformation));
                pix.setDevicePixelRatio(ratio);
                image->setPixmap(pix);
                send->setEnabled(true);
            },
            4);
    };
    connect(number, &QSpinBox::valueChanged, &dialog, load);
    QTimer::singleShot(0, &dialog, [=] { load(number->value()); });
    connect(send, &QPushButton::clicked, &dialog, [&] {
        QPrinter printer(QPrinter::HighResolution);
        printer.setResolution(300);
        const QString docName = QFileInfo(v->path).fileName();
        printer.setDocName(docName.isEmpty() ? tr2("未命名.pdf", "Untitled.pdf") : docName);
        printer.setFromTo(number->value(), number->value());
        QPrintDialog choose(&printer, &dialog);
        choose.setMinMax(1, total);
        choose.setOption(QAbstractPrintDialog::PrintPageRange, true);
        choose.setOption(QAbstractPrintDialog::PrintCurrentPage, true);
        choose.setPrintRange(QAbstractPrintDialog::PageRange);
        if (choose.exec() != QDialog::Accepted)
            return;
        int first = 1, last = total;
        if (printer.printRange() == QPrinter::PageRange) {
            first = qBound(1, printer.fromPage() > 0 ? printer.fromPage() : 1, total);
            last = qBound(1, printer.toPage() > 0 ? printer.toPage() : total, total);
            if (first > last)
                std::swap(first, last);
        } else if (printer.printRange() == QPrinter::CurrentPage) {
            first = last = qBound(1, number->value(), total);
        }
        QList<int> order;
        order.reserve(last - first + 1);
        for (int i = first; i <= last; ++i)
            order.append(i);
        if (printer.pageOrder() == QPrinter::LastPageFirst)
            std::reverse(order.begin(), order.end());
        QProgressDialog progress(tr2("打印中…", "Printing…"), tr2("取消", "Cancel"), 0, order.size(),
                                 &dialog);
        progress.setWindowModality(Qt::WindowModal);
        progress.setMinimumDuration(0);
        QPainter painter;
        if (!painter.begin(&printer)) {
            warn(tr2("无法打开打印机。", "Could not open printer."));
            return;
        }
        for (int step = 0; step < order.size(); ++step) {
            const int i = order[step];
            progress.setValue(step);
            if (progress.wasCanceled()) {
                printer.abort();
                if (painter.isActive())
                    painter.end();
                return;
            }
            QEventLoop wait;
            QImage paper;
            QString error;
            job(
                &wait, [src, i] { return printPage(src, i - 1, false); },
                [&](QImage sheet, QString err) {
                    paper = std::move(sheet);
                    error = err;
                    wait.quit();
                },
                5);
            wait.exec();
            if (progress.wasCanceled() || paper.isNull() || (step > 0 && !printer.newPage())) {
                printer.abort();
                if (painter.isActive())
                    painter.end();
                if (!progress.wasCanceled())
                    warn(error.isEmpty() ? tr2("打印失败。", "Printing failed.") : error);
                return;
            }
            auto rect = painter.viewport();
            auto fit = paper.size().scaled(rect.size(), Qt::KeepAspectRatio);
            QRect out(QPoint(), fit);
            out.moveCenter(rect.center());
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawImage(out, paper);
        }
        if (!painter.end())
            warn(tr2("无法完成打印。", "Could not finish printing."));
        progress.setValue(order.size());
    });
    dialog.exec();
}
} // namespace studio
