#include "formula.h"
#include "features.h"
#include <QGuiApplication>
#include <QDir>
#include <QDebug>
using namespace studio;
static void ensure(bool pass, QString text) {
    if (!pass)
        throw "FAILED " + text;
    qInfo().noquote() << "PASS" << text;
}
int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    Library lib;
    try {
        QDir dir(app.arguments().at(1));
        const QStringList examples{R"(已知 \(x^2+y^2=r^2\)，求半径 \(r\)。)",
                                   R"($$x=\frac{-b\pm\sqrt{b^2-4ac}}{2a}$$)",
                                   R"(\[\int_0^1 x^2\,dx=\frac{1}{3}\])",
                                   R"($\sum_{i=1}^{n}i=\frac{n(n+1)}{2}$)",
                                   R"(\begin{bmatrix}1&2\\3&4\end{bmatrix})",
                                   "x^2 + y^2 = r^2",
                                   "sqrt(a^2+b^2)",
                                   R"(\begin{aligned}\alpha&=\beta^2\\y&=\sqrt{2}\end{aligned})"};
        for (auto& x : examples)
            ensure(!compose(x, 18).math.isEmpty(), x);
        for (QString x : {"$19.99", "2026/12/22", R"(C:\Users\Public)", "C++", "int k = x^2;",
                          "report_2026.txt", "$10 and $20"})
            ensure(!compose(x, 16).rich, x);
        for (QString bad : {"$\\unknown{x}$", "$$x^{2$$", R"(\[\frac{1}\])", R"($\input{bad}$)"}) {
            bool caught = false;
            try {
                compose(bad, 18);
            } catch (const QString&) {
                caught = true;
            }
            ensure(caught && !compose(bad, 18, MathMode::Plain).rich, "reject and preserve " + bad);
        }
        Source page{blank()};
        for (int i = 0; i < examples.size(); ++i) {
            Change e{Op::Insert, 0, -1, examples[i], {}, 18, QColor("#143e52"), {38., 775. - 89 * i}};
            page.bytes = change(page, e);
            qInfo() << "body complete" << i;
            Mark m{-1, FPDF_ANNOT_FREETEXT, {}, QColor("#8a3521"), examples[i]};
            m.anchor = {313., 775. - 89 * i};
            m.size = 16;
            page.bytes = annotate(page, 0, m);
        }
        auto file = dir.filePath("formulas.pdf");
        checkpoint(file, page.bytes);
        auto saved = readLocal(file);
        Pdf pdf({saved});
        auto p = pdf.page(0);
        auto items = objects(p.get());
        auto comments = marks(p.get());
        ensure(items.size() == examples.size() && comments.size() == items.size(),
               "all source groups reopened");
        for (int i = 0; i < examples.size(); ++i)
            ensure(items[i].composed && items[i].text == examples[i] && comments[i].note == examples[i],
                   "round trip " + QString::number(i));
        ensure(pageText(p.get()).contains("求半径"), "searchable CJK prose");
        auto full = pdf.render(0, {1190, 1684});
        auto bare = pdf.render(0, {1190, 1684}, false);
        full.save(dir.filePath("math-pdfium.png"));
        for (int i = 0; i < examples.size(); ++i) {
            auto area = QRect(590, 40 + 178 * i, 560, 172);
            ensure(bare.copy(area) != full.copy(area), "annotation paints " + QString::number(i));
        }
        auto print = pdf.render(0, {2480, 3508}, true, true);
        ensure(print.save(dir.filePath("print-300dpi.png")), "300 dpi PDFium print preview");
        auto old = items[1];
        Change update{Op::Replace, 0, old.index, "更新 $\\frac{1}{n}$ 内容", {}, 21, Qt::blue, {64, 680}};
        auto changed = change({saved}, update);
        auto c = comments[1];
        c.note = R"(修改后 \(\gamma^3\))";
        c.color = Qt::red;
        c.anchor += QPointF(10, -4);
        changed = annotate({changed}, 0, c);
        checkpoint(dir.filePath("math-revised.pdf"), changed);
        Pdf re({changed});
        auto rp = re.page(0);
        ensure(objects(rp.get())[1].text == update.text && marks(rp.get())[1].note == c.note,
               "second edit source");
        auto source = readLocal(dir.filePath("source.pdf"));
        Pdf input({source});
        auto ip = input.page(0);
        auto a = objects(ip.get()).at(1);
        ensure(a.text == "Original 2026", "fixture text");
        update.index = a.index;
        update.pos = {a.m.e, a.m.f};
        update.size = 16;
        auto replaced = change({source}, update);
        checkpoint(dir.filePath("math-replaced.pdf"), replaced);
        Pdf after({replaced});
        auto ap = after.page(0);
        ensure(!pageText(ap.get()).contains(a.text) && pageText(ap.get()).contains("更新"),
               "true replacement");
        update.index = objects(ap.get()).at(1).index;
        update.text = "恢复普通正文";
        auto normal = change({replaced}, update);
        Pdf finalDoc({normal});
        ensure(pageText(finalDoc.page(0).get()).contains(update.text), "convert back to regular PDF text");
    } catch (const QString& error) {
        qCritical().noquote() << error;
        return 1;
    }
    return 0;
}
