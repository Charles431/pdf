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
            QString detail;
            try {
                compose(bad, 18);
            } catch (const QString& err) {
                caught = true;
                detail = err;
            }
            ensure(caught && !compose(bad, 18, MathMode::Plain).rich, "reject and preserve " + bad);
            if (bad.contains("unknown"))
                ensure(detail.contains("\\unknown"), "diagnostic mentions unknown command");
            if (bad.contains("input"))
                ensure(detail.contains("\\input"), "diagnostic mentions blocked command");
        }
        // Extended common academic/AI LaTeX coverage (determinant, dots, styles, accents, binom, norms).
        const QString determinant =
            R"($$A = \begin{pmatrix} a_{11} & a_{12} & a_{13} \\ a_{21} & a_{22} & a_{23} \\ a_{31} & a_{32} & a_{33} \end{pmatrix}, \quad \det(A) = \sum_{\sigma \in S_3} \text{sgn}(\sigma) \prod_{i=1}^{3} a_{i,\sigma(i)}$$)";
        for (const QString& ext : QStringList{
                 determinant,
                 R"($$\mathbf{A} \in \mathbb{R}^{3 \times 3}, \quad \mathcal{L}(x) = \hat{y} + \bar{x} + \vec{v}$$)",
                 R"($$\begin{bmatrix} 1 & \cdots & n \\ \vdots & \ddots & \vdots \\ n & \cdots & 1 \end{bmatrix}$$)",
                 R"($$\binom{n}{k} = \frac{n!}{k!(n-k)!}$$)",
                 R"($$\overline{x+y} = \underline{z}$$)",
                 R"($$x \mapsto x^2, \quad a \implies b \iff c \subseteq d \supseteq e$$)",
                 R"($$\arg\max_x f(x), \inf S, \sup S, \dim(\ker A)$$)",
                 R"($$\begin{Bmatrix} 1 & 2 \\ 3 & 4 \end{Bmatrix} \begin{Vmatrix} x \\ y \end{Vmatrix}$$)",
                 R"($$\Big( \frac{1}{2} \Big) + \big[ x \big] + \|v\|_2$$)",
                 R"($$\begin{aligned} f(x) &= x^2 + 2x + 1 \\ &= (x+1)^2 \end{aligned}$$)",
             })
            ensure(!compose(ext, 16).math.isEmpty(), "extended formula " + ext.left(42));
        // Save and render the determinant formula to verify vector output visually.
        Source detDoc{blank()};
        detDoc.bytes =
            change(detDoc, {Op::Insert, 0, -1, determinant, {}, 14, QColor("#143e52"), {32., 720.}});
        checkpoint(dir.filePath("determinant.pdf"), detDoc.bytes);
        Pdf detPdf({detDoc.bytes});
        ensure(objects(detPdf.page(0).get()).first().text == determinant, "determinant source round-trips");
        ensure(detPdf.render(0, {1190, 1684}).save(dir.filePath("determinant.png")), "determinant rendered");
        // Guard against symbol table shifts by comparing rendered outlines with literal glyphs.
        for (const auto& pair : QList<QPair<QString, QString>>{
                 {"\\in", "∈"}, {"\\notin", "∉"}, {"\\subset", "⊂"}, {"\\subseteq", "⊆"},
                 {"\\implies", "⇒"}, {"\\iff", "⇔"}, {"\\forall", "∀"}, {"\\exists", "∃"},
                 {"\\therefore", "∴"}, {"\\because", "∵"}, {"\\emptyset", "∅"}}) {
            auto a = compose("$" + pair.first + "$", 16).math.boundingRect();
            auto b = compose("$" + pair.second + "$", 16).math.boundingRect();
            ensure(qAbs(a.width() - b.width()) < .1 && qAbs(a.height() - b.height()) < .1 &&
                       qAbs(a.top() - b.top()) < .1,
                   "symbol matches glyph " + pair.first);
        }
        ensure(!compose("已知 x^2+y^2=r^2，求半径。", 16).math.isEmpty(), "undelimited Chinese / ASCII");
        ensure(!compose(R"(计算 \frac{a}{b}，再求值。)", 16).math.isEmpty(), "undelimited Chinese / LaTeX");
        ensure(compose("(a+b)/(c+d)", 18).math.boundingRect().height() > 20, "ASCII fraction");
        ensure(compose(R"($12/34$)", 18).math.boundingRect().height() > 20, "multi-digit fraction");
        ensure(compose(R"($\sum\limits_{j=1}^{12}j$)", 18).rich, "explicit limits");
        auto wrapped = compose("这是包含行内公式 $x^2$ 的多行中文测试段落。", 16, MathMode::Auto, {}, 0, 132);
        ensure(wrapped.runs.size() >= 3 && wrapped.box.width() <= 134,
               "wrap Chinese prose without splitting math");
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
        Change move{Op::Transform, 0, items[3].index};
        move.pos = {12, 2};
        auto shifted = change({saved}, move);
        Pdf moved({shifted});
        auto mp = moved.page(0);
        auto summary = objects(mp.get());
        ensure(summary.at(3).composed && qAbs(summary.at(3).m.e - items[3].m.e - 12) < .1,
               "move formula preserves source");
        Change group{Op::Insert, 0, -1, examples.join("\n"), {}, 16, QColor("#10364d"), {40, 760}};
        auto pasted = change({blank()}, group);
        Pdf answer({pasted});
        auto answerPage = answer.page(0);
        auto groupObj = objects(answerPage.get());
        ensure(groupObj.size() == 1 && groupObj.first().text == group.text &&
                   pageText(answerPage.get()).contains("求半径"),
               "eight-line AI paste, one editable body block");
        Mark answerMark{-1, FPDF_ANNOT_FREETEXT, {}, QColor(28, 120, 114, 155), group.text};
        answerMark.anchor = {310, 760};
        answerMark.size = 16;
        auto withMark = annotate({pasted}, 0, answerMark);
        checkpoint(dir.filePath("math-paste.pdf"), withMark);
        Pdf complete({withMark});
        auto cp = complete.page(0);
        ensure(marks(cp.get()).first().note == group.text, "eight-line FreeText paste source");
        auto example = change(
            {saved}, {Op::Insert, 0, -1, "正文 / 可编辑公式", "Dengb", 13, QColor("#143e52"), {38, 810}});
        example = change(
            {example}, {Op::Insert, 0, -1, "批注 / FreeText", "Dengb", 13, QColor("#8a3521"), {313, 810}});
        example =
            change({example},
                   {Op::Insert, 0, -1, "PDF Studio / 0.3.0", "arialbd", 10, QColor("#577386"), {38, 58}});
        example = change({example}, {Op::Insert,
                                     0,
                                     -1,
                                     "左列选“编辑原文”，右列用“选择批注”。",
                                     "Deng",
                                     11,
                                     QColor("#577386"),
                                     {313, 58}});
        checkpoint(dir.filePath("editable-examples.pdf"), example);
        // Consecutive ASCII spaces in Chinese, English, monospace, and math-adjacent prose.
        Source spaced{blank()};
        const QList<QPair<QString, QString>> spaceCases{
            {"正文  /  可编辑公式", "Dengb"},
            {"中文  测试   三空格", "Deng"},
            {"PDF Studio  0.3.1", "arialbd"},
            {"A   B C  D", "arial"},
            {"标题  副标", "simsun"},
            {"甲   乙", "msyh"},
            {"x  y", "cour"},
            {"  Hello  World  ", "arial"},
            {R"(已知  \(x^2+y^2=r^2\)  求半径。)", {}},
            {R"(更新  $\frac{1}{n}$   内容)", {}},
        };
        for (int i = 0; i < spaceCases.size(); ++i) {
            Change se{Op::Insert, 0, -1, spaceCases[i].first, spaceCases[i].second, 16,
                      QColor("#143e52"), {40., 770. - 56 * i}};
            spaced.bytes = change(spaced, se);
        }
        // Also verify replacing standard Helvetica text with consecutive spaces.
        auto spacedSaved = dir.filePath("spaces.pdf");
        checkpoint(spacedSaved, spaced.bytes);
        Pdf spacedDoc({spaced.bytes});
        auto spacedPage = spacedDoc.page(0);
        auto spacedObjs = objects(spacedPage.get());
        ensure(spacedObjs.size() == spaceCases.size(), "all consecutive-space objects reopened");
        ensure(spacedObjs[8].composed && spacedObjs[8].text == spaceCases[8].first &&
                   spacedObjs[9].composed && spacedObjs[9].text == spaceCases[9].first,
               "math-adjacent consecutive spaces source preserved");
        // Verify replacing existing standard Helvetica object with consecutive spaces.
        Source stdSrc{readLocal(dir.filePath("source.pdf"))};
        Pdf stdPdf(stdSrc);
        auto stdObj = objects(stdPdf.page(0).get()).at(1);
        ensure(stdObj.font.startsWith("Helvetica") && stdObj.text == "Original 2026",
               "standard Helvetica fixture ready");
        Change stdSpace{Op::Replace, 0, stdObj.index, "Edited  2026   OK", {}, 16,
                        QColor("#143e52"), {stdObj.m.e, stdObj.m.f}};
        auto stdOut = change(stdSrc, stdSpace);
        checkpoint(dir.filePath("spaces-helvetica.pdf"), stdOut);
        ensure(pageText(Pdf({stdOut}).page(0).get()).contains("Edited 2026 OK"),
               "standard Helvetica consecutive spaces saved and reopened");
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
