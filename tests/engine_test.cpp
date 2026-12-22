#include "document.h"
#include "features.h"
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QFile>
#include <QDir>
#include <QDebug>
using namespace studio;
QByteArray read(const QString& path) {
    QFile f(path);
    if (!f.open(QFile::ReadOnly))
        throw QString("missing ") + path;
    return f.readAll();
}
void write(const QString& path, const QByteArray& b) {
    QFile f(path);
    if (!f.open(QFile::WriteOnly) || f.write(b) != b.size())
        throw QString("write");
}
void require(bool b, QString what) {
    if (!b)
        throw what;
    qInfo().noquote() << "PASS" << what;
}
Object findText(const Source& src, QString part, int page = 0) {
    Pdf d(src);
    auto p = d.page(page);
    for (auto& o : objects(p.get()))
        if (o.text.contains(part))
            return o;
    throw QString("missing ") + part + " in " + pageText(p.get());
}
Change replace(const Object& o, QString s) {
    return {Op::Replace, 0, o.index, s, {}, o.size, o.color, {o.m.e, o.m.f}};
}
QList<QPointF> glyphOrigins(const Source& src, const Object& object) {
    Pdf pdf(src);
    auto page = pdf.page(0);
    auto target = FPDFPage_GetObject(page.get(), object.index);
    Text text(FPDFText_LoadPage(page.get()));
    QList<QPointF> positions;
    for (int i = 0; i < FPDFText_CountChars(text.get()); ++i) {
        if (FPDFText_GetTextObject(text.get(), i) != target || FPDFText_IsGenerated(text.get(), i))
            continue;
        double x, y;
        if (!FPDFText_GetCharOrigin(text.get(), i, &x, &y))
            throw QString("missing glyph origin");
        positions.append({x, y});
    }
    return positions;
}
bool samePositions(const Source& a, const Object& before, const Source& b, const Object& after) {
    const auto from = glyphOrigins(a, before), to = glyphOrigins(b, after);
    if (from.size() != before.text.trimmed().size() || from.size() != to.size() || from.size() < 2)
        return false;
    for (qsizetype i = 0; i < from.size(); ++i)
        if ((from[i] - to[i]).manhattanLength() > .001)
            return false;
    return true;
}
int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    Library lib;
    english = true;
    qInstallMessageHandler([](QtMsgType, const QMessageLogContext&, const QString& s) {
        fprintf(stderr, "%s\n", s.toUtf8().constData());
    });
    try {
        QDir::setCurrent(app.arguments().at(1));
        for (QString file : {"source", "rotated"}) {
            Source original{read(file + ".pdf")};
            auto a = findText(original, "Original");
            Source first{change(original, replace(a, "Edited 42"))};
            auto b = findText(first, "原始文字");
            Source second{change(first, replace(b, "最新结果：增长 25%"))};
            auto c = findText(second, "Edited");
            auto data = change(second, replace(c, "季度报告 2027"));
            write(file + "-saved.pdf", data);
            Pdf saved({read(file + "-saved.pdf")});
            auto text = pageText(saved.page(0).get());
            qInfo().noquote() << file << data.size() << text;
            require(text.contains("最新结果：增长 25%") && text.contains("季度报告 2027") &&
                        !text.contains("Original") && !text.contains("Edited") && !text.contains("原始文字"),
                    file + " reopen mixed text");
            require(read(file + ".pdf") == original.bytes, file + " input unchanged");
            auto cmd = replace(findText(saved.src, "季度报告"), "");
            cmd.op = Op::Remove;
            Pdf erased({change(saved.src, cmd)});
            require(!pageText(erased.page(0).get()).contains("季度报告"), "deleted");
        }
        Source src{read("source.pdf")};
        Source layered{read("layers.pdf")};
        auto layerEdit = replace(findText(layered, "OLDFRAG"), "替换片段 42");
        layerEdit.size = 19;
        layerEdit.color = QColor(4, 119, 112);
        layerEdit.pos += QPointF(5, -4);
        auto layeredResult = change(layered, layerEdit);
        write("layers-saved.pdf", layeredResult);
        Pdf layerPdf({layeredResult});
        auto resultText = pageText(layerPdf.page(0).get());
        auto replaceObj = findText(layerPdf.src, "替换片段");
        require(resultText.contains("Prefix") && resultText.contains("Tail") &&
                    !resultText.contains("OLDFRAG") && pageText(layerPdf.page(1).get()).contains("OLDFRAG"),
                "fragment target only, raster underlay, CropBox");
        require(qAbs(replaceObj.size - 19) < .01 && qAbs(replaceObj.m.e - 145) < .01 &&
                    qAbs(replaceObj.color.green() - 119) <= 1,
                "style and position round trip");
        auto rejects = [](auto f) {
            try {
                f();
                return false;
            } catch (const QString&) {
                return true;
            }
        };
        require(rejects([] { Pdf d({"%PDF-1.7\ninvalid"}); }), "corrupt PDF rejected");
        require(rejects([] { Pdf d({read("locked.pdf"), "bad"}); }), "wrong password rejected");
        Pdf lock({read("locked.pdf"), "studio"});
        Source duplicate{read("duplicate.pdf")};
        auto overlapping = replace(findText(duplicate, "DoubleText"), "OnlyOne");
        require(rejects([&] { change(duplicate, overlapping); }), "overlapping original is rejected");
        require(lock.encrypted && lock.count == 3 && rejects([&] { lock.editable(); }),
                "password open and edit lock");
        Pdf signedDoc({read("signed-field.pdf")});
        require(signedDoc.signedFile && rejects([&] { signedDoc.editable(); }),
                "simulated signature field edit lock");
        require(!findText(src, "Skewed", 1).reason.isEmpty(), "skew locked");
        for (QString filename : {"source.pdf", "rotated.pdf", "stroke.pdf"}) {
            Source initial{read(filename)};
            QString phrase = filename == "stroke.pdf" ? "年度分析报告" : "年度分析，原始文字。";
            auto run = findText(initial, phrase);
            Source two{reshapeText(initial, 0, run.index, 2)};
            auto left = findText(two, phrase.left(2));
            require(left.text.trimmed() == phrase.left(2) &&
                        findText(two, phrase.mid(2)).index == left.index + 1,
                    "split " + filename);
            Source one{reshapeText(two, 0, left.index, 0)};
            require(samePositions(initial, run, one, findText(one, phrase)), "merge " + filename);
        }
        auto latin = findText(src, "Original");
        auto symbol = replace(latin, "Revenue 收入 € 25%");
        require(findText({change(src, symbol)}, symbol.text).index == latin.index,
                "automatic mixed font coverage");
        Source twoLatin{reshapeText(src, 0, latin.index, 4)};
        require(findText({reshapeText(twoLatin, 0, latin.index, 0)}, "Original").index == latin.index,
                "Latin merge and split");
        auto wrapped = reshapeText(src, 0, latin.index, 4, 30);
        require(qAbs(findText({wrapped}, "inal").m.f - latin.m.f + 30) < .02, "split with line spacing");
        require(rejects([&] { reshapeText(src, 0, latin.index, 0); }), "reject incompatible merge");
        Source outline{read("stroke.pdf")};
        auto heading = findText(outline, "年度分析报告");
        require(heading.reason.isEmpty() && heading.stroke && qAbs(heading.stroke->width - .71314f) < .0005,
                "solid stroke parsed");
        require(!findText(outline, "Dashed").reason.isEmpty() &&
                    !findText(outline, "Hidden").reason.isEmpty(),
                "dashed and invisible text remain protected");
        auto headingEdit = replace(heading, "年度审核指南");
        headingEdit.color = QColor("#2e714c");
        Source revised{change(outline, headingEdit)};
        write("stroke-saved.pdf", revised.bytes);
        auto afterHeading = findText(revised, "年度审核指南");
        require(samePositions(outline, heading, revised, afterHeading),
                "edited title glyph positions preserved");
        require(samePositions(outline, findText(outline, "资料库"), revised, findText(revised, "资料库")),
                "neighbor glyph positions preserved");
        require(afterHeading.stroke && afterHeading.stroke->color == headingEdit.color &&
                    afterHeading.color == headingEdit.color &&
                    qAbs(afterHeading.stroke->width - .71314) < .0005,
                "matching fill and outline recolored together");
        auto edge = findText(revised, "Outline");
        auto contrast = replace(edge, "Edited");
        contrast.color = QColor("#883377");
        auto afterEdge = findText({change(revised, contrast)}, "Edited");
        require(afterEdge.stroke && edge.stroke && afterEdge.stroke->color == edge.stroke->color &&
                    afterEdge.color == contrast.color,
                "independent outline color preserved");
        auto moveHeading = Change{Op::Transform, 0, afterHeading.index};
        moveHeading.pos = {0, -7};
        Source shiftedHeading{change(revised, moveHeading)};
        auto movedHeading = findText(shiftedHeading, "年度审核指南");
        require(movedHeading.stroke && qAbs(movedHeading.m.f - afterHeading.m.f + 7) < .01, "outlined drag");
        auto erasedHeading = change(shiftedHeading, {Op::Remove, 0, movedHeading.index});
        require(!pageText(Pdf({erasedHeading}).page(0).get()).contains("年度审核指南"), "outlined removal");
        auto insertion =
            Change{Op::Insert, 0, -1, "额外文字 36", "Deng", 16, QColor(20, 30, 40, 120), {300, 625}};
        Source added{change(src, insertion)};
        auto obj = findText(added, "额外文字");
        for (QString family :
             {"Dengb", "msyh", "simsun", "simhei", "simkai", "simfang", "times", "arial", "cour"}) {
            auto e = insertion;
            e.font = family;
            if (family == "times" || family == "arial" || family == "cour")
                e.text = "Latin 99";
            bool ttc = family == "msyh" || family == "simsun";
            if (!QFileInfo::exists(qEnvironmentVariable("WINDIR") + "/Fonts/" + family +
                                   (ttc ? ".ttc" : ".ttf"))) {
                qInfo() << "SKIP missing font" << family;
                continue;
            }
            auto test = change(src, e);
            require(findText({test}, e.text).index >= 0, "font " + family);
        }
        auto fresh = change({blank()}, insertion);
        require(findText({fresh}, "额外文字").index >= 0, "edit a new document");
        auto onSide = insertion;
        onSide.pos = {510, 180};
        Source insertedSide{change({read("rotated.pdf")}, onSide)};
        auto rotatedObject = findText(insertedSide, "额外文字");
        require(qAbs(rotatedObject.m.b - 1) < .01, "new text upright on rotated page");
        auto bad = replace(obj, "中文");
        bad.font = "arial";
        require(rejects([&] { change(added, bad); }), "missing glyph rolls back");
        auto moved = Change{Op::Transform, 0, obj.index};
        moved.pos = {8, 10};
        moved.scale = 1.1;
        Source shifted{change(added, moved)};
        require(qAbs(findText(shifted, "额外文字").m.e - 308) < .05, "text add + move + scale");
        Change image;
        image.op = Op::Image;
        image.pos = {190, 24};
        image.width = 40;
        image.image = QImage(48, 32, QImage::Format_ARGB32);
        image.image.fill(QColor(60, 126, 245, 120));
        Source photo{change(src, image)};
        auto last = objects(Pdf(photo).page(0).get()).last();
        require(last.kind == FPDF_PAGEOBJ_IMAGE, "transparent image insert");
        moved.index = last.index;
        Source changed{change(photo, moved)};
        require(qAbs(objects(Pdf(changed).page(0).get()).last().box.width() - 44) < .1,
                "image drag and scale");
        auto deleted = change(changed, {Op::Remove, 0, last.index});
        require(objects(Pdf({deleted}).page(0).get()).last().kind == FPDF_PAGEOBJ_TEXT, "image removed");
        Source annotated = src;
        int k = 0;
        for (int type : {9, 10, 12, 1, 5, 6, 15, 15}) {
            Mark m{-1, type, {45., 585. - k * 47, 130, 24}, QColor(220, 60, 30, 160), "备注 123"};
            m.stroke = {m.box.topLeft(), m.box.center() + QPointF(0, 9), m.box.bottomRight()};
            m.arrow = k == 7;
            auto prev = Pdf(annotated).render(0, {540, 720});
            annotated = {annotate(annotated, 0, m)};
            auto after = Pdf(annotated).render(0, {540, 720});
            qInfo() << "Annotation" << type << "visible" << (prev != after);
            require(prev != after, QString("render annotation %1").arg(k));
            ++k;
        }
        write("annotated.pdf", annotated.bytes);
        for (auto mark : marks(Pdf(annotated).page(0).get())) {
            auto before = Pdf(annotated).render(0, {1080, 1440});
            mark.box.translate(190, 4);
            auto shifted = annotate(annotated, 0, mark);
            Pdf checkShift({shifted});
            auto reopened = marks(checkShift.page(0).get()).at(mark.index);
            auto after = checkShift.render(0, {1080, 1440});
            require(QLineF(mark.box.center(), reopened.box.center()).length() < .02 &&
                        before.copy(0, 0, 400, 1440) != after.copy(0, 0, 400, 1440) &&
                        before.copy(420, 0, 570, 1440) != after.copy(420, 0, 570, 1440),
                    QString("move annotation including geometry %1").arg(mark.index));
        }
        auto m = marks(Pdf(annotated).page(0).get()).at(3);
        m.note = "修改后的批注";
        m.color = QColor(50, 80, 200, 155);
        auto updated = annotate(annotated, 0, m);
        require(marks(Pdf({updated}).page(0).get()).at(3).note == m.note, "note update");
        require(marks(Pdf({annotate({updated}, 0, m, true)}).page(0).get()).size() == 7, "note removal");
        auto rotated = pages(src, {PageOp::Rotate, 0, 1});
        require(Pdf({rotated}).render(0, {720, 540}).width() == 720 &&
                    inspect(Pdf({rotated})).sizes.first().width() == 720,
                "rotate page");
        Source merged{pages(src, {PageOp::Import, 3, 0, {}, src})};
        require(Pdf(merged).count == 6, "merge");
        auto extracted = pages(merged, {PageOp::Extract, 0, 0, parseRange("3,1-2", 6)});
        require(pageText(Pdf({extracted}).page(0).get()).contains("第三页"), "extract order");
        require(pageText(Pdf({pages(src, {PageOp::Move, 1, 0})}).page(0).get()).contains("Second"),
                "reorder");
        require(Pdf({pages(src, {PageOp::Blank, 1})}).count == 4 &&
                    Pdf({pages(src, {PageOp::Remove, 1})}).count == 2,
                "insert/delete page");
        require(Pdf({blank()}).count == 1, "new document");
        Pdf original(src);
        auto f = frame(original, 0, {540, 720});
        require(inspect(original).outline.size() == 2 && !f.glyphs.isEmpty() &&
                    search(original, 0, 3, "原始文字").size() == 1,
                "outline, glyph selection, search");
        QTemporaryDir dir;
        auto folder = dir.path() + "/中文/" + QString("测试路径/").repeated(52);
        require(QDir().mkpath(folder), "long directory");
        auto path = folder + "副本.pdf";
        safeSave(path, src);
        require(readLocal(path) == src.bytes, "safe save long path");
        require(rejects([&] { safeSave(path, added, "stale", true); }) && readLocal(path) == src.bytes,
                "external edit protection");
        require(rejects([&] { safeSave(path, {"broken"}, digest(src.bytes), true); }) &&
                    readLocal(path) == src.bytes,
                "invalid output preserves input");
        safeSave(path, added, digest(src.bytes), true);
        require(readLocal(path) == added.bytes && QDir(folder).entryList({"*.bak"}).size() == 1,
                "safe overwrite with backup");
        checkpoint(dir.filePath("recovery.pdf"), shifted.bytes);
        require(findText({readLocal(dir.filePath("recovery.pdf"))}, "额外文字").index >= 0,
                "checkpoint reopen");
        for (auto file : {"long.pdf", "large.pdf"}) {
            QElapsedTimer time;
            time.start();
            Pdf sample({read(file)});
            auto meta = inspect(sample);
            auto ms1 = time.elapsed();
            auto first = sample.render(0, {810, 1080});
            auto ms2 = time.elapsed();
            auto lastPage = sample.render(sample.count - 1, {810, 1080});
            auto ms3 = time.elapsed();
            require(first != lastPage && meta.sizes.size() == sample.count, "render first and last");
            if (sample.count == 1000)
                require(search(sample, 0, sample.count, "final-needle").value(0).page == 999,
                        "full search page 1000");
            qInfo() << "BENCH" << file << sample.src.bytes.size() << sample.count
                    << "open,first,last,search (ms)" << ms1 << ms2 - ms1 << ms3 - ms2 << time.elapsed() - ms3;
        }
        return 0;
    } catch (const QString& s) {
        qCritical().noquote() << "FAIL" << s;
        return 1;
    }
}
