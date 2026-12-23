#include "window.h"
#include "batch.h"
#include <QtTest/QTest>
#include <cstdio>
using namespace studio;
void ensure(bool ok, QString name) {
    if (!ok)
        throw name;
    qInfo().noquote() << "PASS" << name;
}
template <class F> void until(F fn, QString what, int timeout = 15000) {
    QElapsedTimer t;
    t.start();
    while (!fn() && t.elapsed() < timeout)
        QTest::qWait(20);
    ensure(fn(), what);
}
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    english = app.arguments().contains("--english");
    for (auto file : {"msyh.ttc", "msyhbd.ttc", "segoeui.ttf", "arial.ttf", "Deng.ttf", "simsun.ttc"})
        QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR") + "/Fonts/" + file);
    app.setOrganizationName("StudioTest");
    app.setApplicationName("StudioTest");
    app.setStyle("Fusion");
    app.setWindowIcon(QIcon(":/studio.ico"));
    QDir::setCurrent(app.arguments().at(1));
    auto folder = QDir::currentPath() + "/testing";
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder);
    QSettings().clear();
    qInstallMessageHandler([](QtMsgType, const QMessageLogContext&, const QString& s) {
        if (!s.startsWith("This plugin"))
            fprintf(stderr, "%s\n", s.toUtf8().constData());
    });
    Library library;
    worker().setMaxThreadCount(1);
    int result = 0;
    try {
        const bool crashPair = app.arguments().contains("--crash") || app.arguments().contains("--recover");
        Studio w(crashPair ? qEnvironmentVariable("STUDIO_TEST_CRASH_DIR", folder + "/crash-pair") : folder);
        // Reproduce the wide fit-to-width layout where the title was locked.
        w.resize(app.arguments().contains("--stroke") ? QSize(2560, 1368) : QSize(1310, 880));
        w.show();
        QTest::qWait(80);
        QString unexpected;
        bool cancelDraft = false;
        QTimer answer;
        answer.setInterval(40);
        QObject::connect(&answer, &QTimer::timeout, &w, [&] {
            for (auto obj : QApplication::topLevelWidgets()) {
                auto box = qobject_cast<QMessageBox*>(obj);
                if (!box || !box->isVisible())
                    continue;
                qInfo().noquote() << "dialog" << box->text();
                if (cancelDraft && box->text().contains("尚未应用") &&
                    (box->standardButtons() & QMessageBox::Cancel)) {
                    cancelDraft = false;
                    box->button(QMessageBox::Cancel)->click();
                } else if (box->standardButtons() & QMessageBox::Yes)
                    box->button(QMessageBox::Yes)->click();
                else {
                    unexpected = box->text();
                    box->accept();
                }
            }
        });
        answer.start();
        auto waitPage = [&](int page) {
            until([&] { return w.ready() && w.ready()->visibleFrame(page); },
                  "render page " + QString::number(page + 1));
            QTest::qWait(100);
        };
        if (app.arguments().contains("--ruler")) {
            w.openFile("rotated.pdf");
            waitPage(0);
            auto v = w.ready();
            auto hash = digest(v->rev().src.bytes);
            auto ruler = v->ruler;
            ensure(ruler && ruler->isVisible() && v->rulerSpans().size() == 1, "ruler shown on rotated page");
            auto button = w.findChild<QPushButton*>("toggleRuler");
            QTest::mouseClick(button, Qt::LeftButton);
            ensure(ruler->isHidden(), "hide ruler");
            QTest::mouseClick(button, Qt::LeftButton);
            waitPage(0);
            auto point = v->layoutPages[0].topLeft() + QPointF(180, 143) * v->zoom;
            auto to = ruler->mapFromGlobal(v->viewport()->mapToGlobal(point.toPoint()));
            QTest::mousePress(ruler, Qt::LeftButton, Qt::NoModifier, QPoint(86, 12));
            QTest::mouseMove(ruler, to, 10);
            QTest::mouseRelease(ruler, Qt::LeftButton, Qt::NoModifier, to);
            ensure(v->guides.value(0).size() == 1 && qAbs(v->guides[0].first() - 143) < 1,
                   "drag horizontal guide");
            w.setTool(Tool::Text);
            QTest::mouseClick(v->viewport(), Qt::LeftButton, Qt::NoModifier, point.toPoint() + QPoint(0, 3));
            ensure(w.editor && qAbs(w.editor->anchor.y() - v->guides[0].first()) < .05, "snap text baseline");
            w.setTool(Tool::Read);
            w.changeZoom(2);
            waitPage(0);
            v->horizontalScrollBar()->setValue(135);
            ensure(qAbs(v->rulerSpans()[0].width() - v->rev().info.sizes[0].width() * v->zoom) < .1 &&
                       qAbs(v->rulerSpans()[0].left() - (v->layoutPages[0].left() - 135)) < 1,
                   "zoom and horizontal scroll");
            QTest::mouseMove(v->viewport(), QPoint(220, 145), 10);
            QTest::qWait(50);
            ensure(qAbs(v->pointerX - 220) < 1, "pointer marker");
            w.grab().save("ruler.png");
            const QPoint anchor(310, 205);
            auto anchored = [&] {
                return (QPointF(anchor) +
                        QPointF(v->horizontalScrollBar()->value(), v->verticalScrollBar()->value()) -
                        v->layoutPages[0].topLeft()) /
                       v->zoom;
            };
            auto prior = anchored();
            auto before = v->zoom;
            QWheelEvent wheel(anchor, v->viewport()->mapToGlobal(anchor), QPoint(), QPoint(0, 120),
                              Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(v->viewport(), &wheel);
            waitPage(0);
            qInfo() << "wheel anchor displacement DIP" << QLineF(prior, anchored()).length() * v->zoom;
            ensure(v->zoom > before && QLineF(prior, anchored()).length() * v->zoom < 1.5,
                   "wheel zoom without Ctrl anchored to pointer");
            auto prev = v->horizontalScrollBar()->value();
            QTest::mousePress(v->viewport(), Qt::MiddleButton, Qt::NoModifier, anchor);
            QTest::mouseMove(v->viewport(), anchor - QPoint(25, 30), 20);
            QTest::mouseRelease(v->viewport(), Qt::MiddleButton, Qt::NoModifier, anchor - QPoint(25, 30));
            ensure(v->horizontalScrollBar()->value() > prev, "middle button pan");
            QTest::keyClick(v, Qt::Key_PageDown);
            ensure(v->page == 1, "page down");
            QTest::keyClick(v, Qt::Key_PageUp);
            ensure(v->page == 0, "page up");
            for (auto control : w.findChildren<QPushButton*>())
                if (control->text() == "适应宽度" || control->text() == "适应窗口")
                    throw QString("unexpected fit action");
            w.mode(Mode::Facing);
            waitPage(0);
            ensure(v->rulerSpans().size() == 2, "paired page boundaries");
            QTest::mouseClick(ruler, Qt::RightButton, Qt::NoModifier, QPoint(80, 10));
            ensure(v->guides.isEmpty() && !v->dirty() && digest(v->rev().src.bytes) == hash,
                   "guides never touch PDF");
            w.closeTab(0);
        } else if (app.arguments().contains("--pictures")) {
            auto path = folder + "/paste-picture.pdf";
            QDir().mkpath(folder);
            checkpoint(path, readLocal("source.pdf"));
            w.openFile(path);
            waitPage(0);
            auto v = w.ready();
            auto cb = QApplication::clipboard();
            auto at = [&](QPointF p) {
                return (v->layoutPages[0].topLeft() + v->visibleFrame(0)->display.map(p) * v->zoom -
                        QPointF(v->horizontalScrollBar()->value(), v->verticalScrollBar()->value()))
                    .toPoint();
            };
            auto button = w.findChild<QPushButton*>("insertPicture");
            ensure(button && button->menu()->actions().size() == 2, "two image actions");
            cb->clear();
            QTest::keyClick(v, Qt::Key_V, Qt::ControlModifier);
            ensure(!v->dirty() && !v->busy, "empty clipboard safe");
            QImage image(320, 180, QImage::Format_ARGB32);
            image.fill(Qt::transparent);
            image.setDevicePixelRatio(2);
            {
                QPainter paint(&image);
                paint.setBrush(QColor("#bd2945"));
                paint.setPen(Qt::NoPen);
                paint.drawEllipse(25, 10, 108, 72);
            }
            auto orig = v->visibleFrame(0)->pixels;
            cb->setImage(image);
            QTest::keyClick(v, Qt::Key_V, Qt::ControlModifier);
            waitPage(0);
            auto obj = v->visibleFrame(0)->items.last();
            ensure(obj.kind == FPDF_PAGEOBJ_IMAGE && qAbs(obj.box.width() - 120) < .1 &&
                       qAbs(obj.box.width() / obj.box.height() - 320. / 180) < .02,
                   "high DPI and aspect ratio");
            auto raster = v->visibleFrame(0)->pixels;
            auto corner = at(obj.box.topLeft() + QPointF(3, 3)) - v->layoutPages[0].topLeft().toPoint();
            ensure(orig != raster && orig.pixelColor(corner) == raster.pixelColor(corner),
                   "transparent PNG corner preserved");
            auto from = at(obj.box.center());
            QTest::mousePress(v->viewport(), Qt::LeftButton, Qt::NoModifier, from);
            QTest::mouseMove(v->viewport(), from + QPoint(48, 30), 40);
            QTest::mouseRelease(v->viewport(), Qt::LeftButton, Qt::NoModifier, from + QPoint(48, 30));
            waitPage(0);
            auto next = v->visibleFrame(0)->items.last();
            ensure(next.box.left() > obj.box.left() + 10, "move pasted image");
            auto selectImage = [&] {
                QTest::mouseClick(v->viewport(), Qt::LeftButton, Qt::NoModifier,
                                  at(v->visibleFrame(0)->items.last().box.center()));
                ensure(w.inspector->isVisible() && v->selected.kind == FPDF_PAGEOBJ_IMAGE, "image controls");
            };
            selectImage();
            w.scaleField->setValue(75);
            QTest::mouseClick(w.apply, Qt::LeftButton);
            waitPage(0);
            ensure(qAbs(v->visibleFrame(0)->items.last().box.width() - 90) < .05, "proportional resize");
            selectImage();
            QTest::mouseClick(w.del, Qt::LeftButton);
            waitPage(0);
            ensure(v->visibleFrame(0)->items.last().kind == FPDF_PAGEOBJ_TEXT, "delete image");
            w.undo(-1);
            waitPage(0);
            w.undo(1);
            waitPage(0);
            ensure(v->cursor == 4, "redo image deletion");
            w.undo(-1);
            waitPage(0);
            QTest::mouseClick(v->viewport(), Qt::LeftButton, Qt::NoModifier, at({90, 599}));
            ensure(w.editor, "text selected");
            auto mime = new QMimeData;
            mime->setText("文本优先");
            mime->setImageData(image);
            cb->setMimeData(mime);
            auto input = w.editor->input;
            input->selectAll();
            QTest::keyClick(input, Qt::Key_V, Qt::ControlModifier);
            ensure(input->toPlainText() == "文本优先" && !v->busy, "text wins when both formats available");
            cb->setImage(image);
            QTest::keyClick(input, Qt::Key_V, Qt::ControlModifier);
            ensure(input->toPlainText() == "文本优先" && !v->busy, "pending input retained");
            QTest::mouseClick(w.editor->accept, Qt::LeftButton);
            waitPage(0);
            ensure(w.save(v, false) && unexpected.isEmpty(), "image and text saved");
            w.closeTab(0);
            w.openFile(path);
            waitPage(0);
            v = w.ready();
            ensure(v->visibleFrame(0)->items.last().kind == FPDF_PAGEOBJ_IMAGE, "image reopened");
            w.closeTab(0);
        } else if (app.arguments().contains("--drag")) {
            auto path = folder + "/drag.pdf";
            QDir().mkpath(folder);
            checkpoint(path, readLocal("layers.pdf"));
            w.openFile(path);
            waitPage(0);
            auto v = w.ready();
            w.sections->setCurrentIndex(3);
            w.setTool(Tool::Rectangle);
            auto pt = [&](QPointF p) {
                return (v->layoutPages[0].topLeft() + p * v->zoom -
                        QPointF(v->horizontalScrollBar()->value(), v->verticalScrollBar()->value()))
                    .toPoint();
            };
            auto a = pt({64, 116}), end = pt({185, 163});
            v->pageRequests = v->emptyPaints = 0;
            QTest::mousePress(v->viewport(), Qt::LeftButton, Qt::NoModifier, a);
            for (int i = 1; i <= 40; ++i)
                QTest::mouseMove(v->viewport(), a + (end - a) * i / 40, 1);
            QTest::mouseRelease(v->viewport(), Qt::LeftButton, Qt::NoModifier, end);
            until([&] { return !v->busy; }, "annotation committed");
            v->viewport()->grab().save("commit-frame.png");
            waitPage(0);
            qInfo() << "COMMIT requests" << v->pageRequests << "empty paints" << v->emptyPaints;
            w.setTool(Tool::Pick);
            v->pageRequests = v->emptyPaints = 0;
            double oldZoom = v->zoom;
            QTest::mouseClick(v->viewport(), Qt::LeftButton, Qt::NoModifier, pt({111, 133}));
            waitPage(0);
            qInfo() << "PICK requests" << v->pageRequests << "empty paints" << v->emptyPaints << "zoom"
                    << oldZoom << v->zoom;
            ensure(v->visibleFrame(0)->marks.size() == 1, "created rectangle on complex background");
            ensure(v->emptyPaints == 0 && v->pageRequests == 0 && v->zoom == oldZoom,
                   "selection keeps background and zoom");
            auto drag = [&](QPointF delta, QString tag) {
                auto before = v->visibleFrame(0);
                auto m = before->marks.last();
                auto middle = before->display.map(m.box.center());
                auto start = pt(middle);
                auto goal = pt(middle + delta);
                auto n = v->history.size();
                int rev = v->cursor, clips = v->patches;
                v->emptyPaints = v->pageRequests = 0;
                QTest::mousePress(v->viewport(), Qt::LeftButton, Qt::NoModifier, start);
                until([&] { return v->patches > clips; }, "isolated tile ready");
                ensure(!v->layer.underlay.isNull() && !v->layer.foreground.isNull(),
                       "underlay and transparent layer");
                int blank = 0;
                for (int i = 1; i <= 100; ++i) {
                    QTest::mouseMove(v->viewport(), start + (goal - start) * i / 100, 2);
                    if (!(i % 10)) {
                        auto shot = v->viewport()->grab().toImage();
                        if (i == 50)
                            shot.save("drag-" + tag + ".png");
                        if (shot.pixelColor(start) == Qt::white)
                            ++blank;
                    }
                }
                qInfo() << "DRAG" << tag << "100 move events, full page requests" << v->pageRequests
                        << "placeholder paints" << v->emptyPaints << "white samples" << blank;
                ensure(v->moving && !v->pageRequests && !v->emptyPaints && !blank && v->cursor == rev,
                       "no render, no white, no move revisions");
                QTest::mouseRelease(v->viewport(), Qt::LeftButton, Qt::NoModifier, goal);
                waitPage(0);
                auto fresh = v->visibleFrame(0);
                ensure(v->history.size() == n + 1 && v->cursor == rev + 1 && v->emptyPaints == 0 &&
                           unexpected.isEmpty(),
                       "one commit, no blank");
                ensure(QLineF(fresh->display.map(fresh->marks.last().box.center()), middle + delta).length() <
                           1.5,
                       "correct translated annotation");
                qInfo() << "RELEASE full requests" << v->pageRequests << "empty paints" << v->emptyPaints;
            };
            drag({25, 24}, "crop");
            w.undo(-1);
            waitPage(0);
            ensure(v->cursor == 1, "undo one motion");
            w.undo(1);
            waitPage(0);
            ensure(v->cursor == 2, "redo one motion");
            w.changeZoom(3.7 / v->zoom);
            waitPage(0);
            drag({20, -24}, "370");
            QTest::mouseClick(v->viewport(), Qt::LeftButton, Qt::NoModifier, pt({160, 133}));
            ensure(w.inspector->isVisible(), "reselect");
            w.color = QColor("#701080");
            w.alpha->setValue(60);
            w.content->setText("矩形批注");
            QTest::mouseClick(w.apply, Qt::LeftButton);
            waitPage(0);
            auto m = v->visibleFrame(0)->marks.front();
            qInfo() << "Mark after recolor" << m.note << m.color;
            ensure(m.note == "矩形批注" && qAbs(m.color.alpha() - 153) < 2 && m.color.red() == 112,
                   "change contents color opacity");
            w.changeZoom(1.4 / v->zoom);
            waitPage(0);
            w.pageAction(PageOp::Rotate, 1);
            waitPage(0);
            v->horizontalScrollBar()->setValue(v->horizontalScrollBar()->maximum());
            QTest::qWait(30);
            drag({-26, 30}, "rotate");
            auto frame = v->visibleFrame(0);
            QTest::mouseClick(v->viewport(), Qt::LeftButton, Qt::NoModifier,
                              pt(frame->display.map(frame->marks.first().box.center())));
            QTest::mouseClick(w.del, Qt::LeftButton);
            waitPage(0);
            ensure(v->visibleFrame(0)->marks.isEmpty(), "delete after movement");
            w.undo(-1);
            waitPage(0);
            ensure(v->visibleFrame(0)->marks.size() == 1, "undo deletion");
            w.save(v, false);
            w.closeTab(0);
        } else if (app.arguments().contains("--math")) {
            auto path = folder + "/canvas-math.pdf";
            QDir().mkpath(folder);
            checkpoint(path, readLocal("source.pdf"));
            w.openFile(path);
            waitPage(0);
            auto v = w.ready();
            auto at = [&](QPointF p) {
                return (v->layoutPages[0].topLeft() + v->visibleFrame(0)->display.map(p) * v->zoom -
                        QPointF(v->horizontalScrollBar()->value(), v->verticalScrollBar()->value()))
                    .toPoint();
            };
            auto pick = [&](Tool tool, QPointF pos) {
                w.sections->setCurrentIndex(tool == Tool::Pick || tool == Tool::FreeText ? 3 : 2);
                w.setTool(tool);
                QTest::mouseClick(v->viewport(), Qt::LeftButton, Qt::NoModifier, at(pos));
                ensure(w.editor && w.editor->isVisible(), "click text target");
            };
            auto paste = [&](QString text) {
                auto in = w.editor->input;
                QApplication::clipboard()->setText(text);
                QTest::keyClick(in, Qt::Key_A, Qt::ControlModifier);
                QTest::keyClick(in, Qt::Key_V, Qt::ControlModifier);
                ensure(in->toPlainText() == text, "source preserved");
            };
            auto done = [&] {
                ensure(w.editor->valid && !w.editor->layoutData.math.isEmpty(), "live math preview");
                QTest::mouseClick(w.editor->accept, Qt::LeftButton);
                waitPage(0);
                ensure(!w.editor && unexpected.isEmpty(), "apply checked revision");
            };
            pick(Tool::Edit, {90, 599});
            until([&] { return !v->layer.underlay.isNull(); }, "original text isolated");
            auto input = w.editor->input;
            ensure(input->parentWidget() == v->viewport() && !w.editor->sourceMode && input->hasFocus(),
                   "canvas focus");
            qInfo() << "canvas input" << input->geometry() << input->font().pixelSize()
                    << input->textCursor().position();
            w.grab().save("initial.png");
            ensure(input->textCursor().position() > 0 &&
                       input->textCursor().position() < input->toPlainText().size(),
                   "click positions insertion point");
            QTest::mouseClick(input->viewport(), Qt::LeftButton, Qt::NoModifier, QPoint(1, 12));
            ensure(input->textCursor().position() == 0, "mouse moves caret");
            QTest::keyClick(input, Qt::Key_Delete);
            ensure(input->toPlainText() == "riginal 2026", "Delete acts inside canvas");
            QTest::keyClick(input, Qt::Key_A, Qt::ControlModifier);
            QInputMethodEvent preedit("zhongguorenmingongheguo", {});
            QApplication::sendEvent(input, &preedit);
            int composingWidth = input->width();
            QTest::keyClick(input, Qt::Key_Return, Qt::ControlModifier);
            ensure(w.editor != nullptr && !v->dirty(), "Ctrl+Enter blocked while IME composing");
            QInputMethodEvent ime;
            ime.setCommitString("中文测试");
            QApplication::sendEvent(input, &ime);
            ensure(input->toPlainText() == "中文测试" && composingWidth >= 100,
                   "IME preedit and Chinese commit event");
            w.grab().save("canvas-ime.png");
            paste("$$\\frac{x}$$");
            ensure(!w.editor->valid && w.editor->feedback->isVisible() && !v->dirty(),
                   "invalid syntax retained");
            paste(R"(方程 \(x^2=9\))");
            QTest::qWait(80);
            w.grab().save("math-live.png");
            done();
            pick(Tool::Text, {55, 476});
            paste(R"($$x=\frac{-b\pm\sqrt{b^2-4ac}}{2a}$$)");
            done();
            pick(Tool::FreeText, {308, 607});
            paste(R"(备注 $\alpha + \beta$)");
            done();
            ensure(v->history.size() == 4 && v->visibleFrame(0)->marks.size() == 1, "3 changes");
            w.undo(-1);
            waitPage(0);
            ensure(v->visibleFrame(0)->marks.empty(), "undo FreeText");
            w.undo(1);
            waitPage(0);
            ensure(v->visibleFrame(0)->marks.size() == 1, "redo FreeText");
            ensure(w.save(v, false), "save math");
            w.closeTab(0);
            w.openFile(path);
            waitPage(0);
            v = w.ready();
            pick(Tool::Edit, v->visibleFrame(0)->items.at(1).box.center());
            ensure(w.editor->input->toPlainText().startsWith("方程"), "reopen body source");
            paste("计算 $x^3$");
            done();
            pick(Tool::Pick, v->visibleFrame(0)->marks.front().box.center());
            ensure(w.editor->input->toPlainText().startsWith("备注"), "reopen note source");
            paste("第二次 $x_1$");
            done();
            ensure(w.save(v, false) && unexpected.isEmpty(), "save second edits");
            // Keep the absolute save path in the status bar out of the shared evidence.
            v->viewport()->grab().save("math-final.png");
            bool previewed = false;
            QTimer previewCheck;
            QElapsedTimer timeout;
            timeout.start();
            QObject::connect(&previewCheck, &QTimer::timeout, &w, [&] {
                auto preview = w.findChild<QDialog*>("printWindow");
                if (!preview)
                    return;
                auto image = preview->findChild<QLabel*>("paperPreview");
                if (image && !image->pixmap().isNull()) {
                    previewed = preview->grab().save("print-window.png");
                    preview->reject();
                } else if (timeout.elapsed() > 10000)
                    preview->reject();
            });
            previewCheck.start(75);
            w.printPreview();
            previewCheck.stop();
            ensure(previewed, "print preview generated without submitting a print job");
            w.closeTab(0);
        } else if (app.arguments().contains("--batch")) {
            QTemporaryDir output(QDir::currentPath() + "/队列验证-XXXXXX");
            ensure(output.isValid(), "batch staging folder");
            auto models = output.filePath("语言模型");
            ensure(QDir().mkpath(models), "model directory");
            for (QString lang : {"chi_sim", "eng"}) {
                auto filename = "/" + lang + ".traineddata";
                ensure(QFile::copy(app.arguments().last() + filename, models + filename),
                       "test language file");
            }
            w.settings.setValue("ocr/models", models);
            w.openFile("mixed-scan.pdf");
            waitPage(0);
            w.sections->setCurrentIndex(5);
            QTest::mouseClick(w.findChild<QPushButton*>("launchOcr"), Qt::LeftButton);
            auto dialog = w.batch;
            ensure(dialog && dialog->isVisible(), "launch batch panel");
            auto button = [&](const char* id) { return dialog->findChild<QPushButton*>(id); };
            auto click = [&](const char* id) {
                ensure(button(id) && button(id)->isEnabled(), "enabled " + QString(id));
                QTest::mouseClick(button(id), Qt::LeftButton);
            };
            auto idle = [&] { until([&] { return !dialog->running(); }, "queue finished", 40000); };
            auto grid = dialog->findChild<QTableWidget*>("tasks");
            auto operation = dialog->findChild<QComboBox*>("operation");
            auto range = dialog->findChild<QComboBox*>("taskRange");
            dialog->findChild<QLineEdit*>("outputFolder")->setText(output.path());
            auto statusAt = [&](int row) {
                qInfo().noquote() << grid->item(row, 1)->text() << grid->item(row, 2)->text();
                return grid->item(row, 1)->text();
            };
            const auto missing = output.filePath("待重试.pdf");
            dialog->enqueue(missing);
            auto collision = output.filePath("mixed-scan-OCR.pdf");
            checkpoint(collision, "keep");
            click("accent");
            idle();
            ensure(statusAt(0) == "完成" && statusAt(1) == "失败" && readLocal(collision) == "keep",
                   "collision and isolated failure");
            grid->setCurrentCell(0, 0);
            dialog->findChild<QLineEdit*>("ocrQuery")->setText("中文识别");
            click("findOcr");
            ensure(dialog->findChild<QPlainTextEdit*>("ocrText")->textCursor().hasSelection(),
                   "search recognized text");
            click("copyOcr");
            ensure(QApplication::clipboard()->text().contains("Hello World"), "copy OCR text");
            dialog->findChild<QPlainTextEdit*>("ocrText")->grab().save("ocr.png");
            click("openResult");
            waitPage(0);
            w.query->setText("中文识别测试");
            w.runSearch();
            until([&] { return w.results->count() == 2; }, "two OCR search hits, including rotation");
            ensure(w.current()->path.endsWith("-OCR-1.pdf"), "open published copy");
            w.closeTab(1);
            waitPage(0);
            ensure(QFile::copy("mixed-scan.pdf", missing), "restore missing input");
            click("retry");
            idle();
            ensure(statusAt(1) == "完成" && !QFileInfo::exists(output.filePath("mixed-scan-OCR-2.pdf")),
                   "retry only failed file");
            click("accent");
            QTest::qWait(90);
            click("cancelJobs");
            idle();
            ensure(statusAt(0) == "已取消" && statusAt(1) == "已取消" &&
                       !QFileInfo::exists(output.filePath("mixed-scan-OCR-2.pdf")) &&
                       QDir(output.path()).entryList({".pdfstudio-*"}, QDir::Dirs | QDir::Hidden).isEmpty(),
                   "OCR cancellation leaves completed files alone");
            click("clearQueue");
            operation->setCurrentIndex(1);
            dialog->enqueue("photo.pdf");
            click("preview");
            idle();
            auto compressed = output.filePath("photo-compressed.pdf");
            ensure(statusAt(0) == "已预览" && !QFileInfo::exists(compressed), "preview avoids publishing");
            grid->parentWidget()->grab().save("compression.png");
            dialog->enqueue("mixed-scan.pdf");
            click("accent");
            idle();
            ensure(statusAt(0) == "完成" && statusAt(1) == "完成" &&
                       readLocal(compressed).size() < readLocal("photo.pdf").size() &&
                       readLocal(output.filePath("mixed-scan-compressed.pdf")).size() <
                           readLocal("mixed-scan.pdf").size(),
                   "multiple compressed outputs");
            click("clearQueue");
            dialog->enqueue("long.pdf");
            dialog->enqueue("source.pdf");
            operation->setCurrentIndex(2);
            click("accent");
            QTest::qWait(180);
            click("cancelJobs");
            idle();
            ensure(statusAt(0) == "已取消" && statusAt(1) == "已取消" &&
                       !QDir(output.filePath("long-PNG")).exists(),
                   "cancel removes partial work");
            range->setCurrentIndex(2);
            dialog->findChild<QLineEdit*>("customRange")->setText("1,3,3");
            click("retry");
            idle();
            ensure(statusAt(0) == "完成" && statusAt(1) == "完成" &&
                       QDir(output.filePath("source-PNG")).entryList({"*.png"}, QDir::Files).size() == 2,
                   "batch images, range, repeated pages");
            ensure(QDir(output.path()).entryList({".pdfstudio-*"}, QDir::Dirs | QDir::Hidden).isEmpty(),
                   "clean staging");
            dialog->hide();
            w.closeTab(0);
            auto document = output.filePath("拆分.pdf");
            checkpoint(document, readLocal("rotated.pdf"));
            w.openFile(document);
            waitPage(0);
            auto v = w.ready();
            auto pick = [&](const QString& phrase) {
                auto frame = v->visibleFrame(0);
                for (const auto& item : frame->items)
                    if (item.text.trimmed() == phrase) {
                        auto origin = v->layoutPages[0].topLeft() - QPointF(v->horizontalScrollBar()->value(),
                                                                            v->verticalScrollBar()->value());
                        auto pt = origin + frame->display.map(item.box.center()) * v->zoom;
                        QTest::mouseClick(v->viewport(), Qt::LeftButton, Qt::NoModifier, pt.toPoint());
                        ensure(w.editor && w.editor->isVisible() && !w.inspector->isVisible() &&
                                   w.editor->input->toPlainText().trimmed() == phrase,
                               "select rotated run");
                        return;
                    }
                throw QString("missing run ") + phrase;
            };
            w.sections->setCurrentIndex(2);
            pick("年度分析，原始文字。");
            waitPage(0);
            w.editor->input->setPlainText("保留未应用输入");
            cancelDraft = true;
            w.sections->setCurrentIndex(1);
            ensure(!cancelDraft && w.editor && w.editor->isVisible() && !w.inspector->isVisible() &&
                       w.editor->input->toPlainText() == "保留未应用输入" &&
                       w.sections->currentIndex() == 2 && !v->dirty(),
                   "cancel tool switch preserves unapplied draft");
            w.editor->input->setPlainText("年度分析，原始文字。");
            {
                auto cursor = w.editor->input->textCursor();
                cursor.setPosition(2);
                w.editor->input->setTextCursor(cursor);
            }
            QTimer::singleShot(75, []() {
                if (auto dlg = qobject_cast<QInputDialog*>(QApplication::activeModalWidget()))
                    dlg->accept();
            });
            QTest::mouseClick(w.findChild<QPushButton*>("splitRun"), Qt::LeftButton);
            waitPage(0);
            ensure(v->dirty() && QFileInfo::exists(v->recovery), "rotated split checkpoint");
            pick("年度");
            waitPage(0);
            QTest::mouseClick(w.findChild<QPushButton*>("joinRun"), Qt::LeftButton);
            waitPage(0);
            ensure(v->history.size() == 3, "rejoined as one revision");
            w.undo(-1);
            waitPage(0);
            ensure(v->cursor == 1, "undo join");
            w.undo(1);
            waitPage(0);
            ensure(v->cursor == 2 && w.save(v, false), "redo join and save");
            v->bookmarks = {1};
            w.pageAction(PageOp::Blank);
            waitPage(1);
            ensure(v->bookmarks == QSet<int>{2}, "insert remaps bookmark");
            w.undo(-1);
            waitPage(0);
            ensure(v->bookmarks == QSet<int>{1} && !v->dirty(), "undo restores bookmark and saved revision");
            w.thumbs->movePage(1, 0);
            waitPage(0);
            ensure(v->bookmarks == QSet<int>{0}, "reorder remaps bookmark");
            w.undo(-1);
            waitPage(0);
            ensure(v->bookmarks == QSet<int>{1}, "undo reorder");
            w.closeTab(0);
            ensure(unexpected.isEmpty(), "no unexpected batch dialog");
        } else if (app.arguments().contains("--stroke")) {
            const auto args = app.arguments();
            ensure(args.size() == 6, "outlined text test arguments");
            const auto source = readLocal(args[3]);
            const auto old = args[4], replacement = args[5];
            const auto path = folder + "/stroke-ui.pdf";
            QDir().mkpath(folder);
            checkpoint(path, source);
            w.openFile(path);
            waitPage(0);
            auto v = w.ready();
            auto locate = [&](const QString& match) {
                for (const auto& o : v->visibleFrame(0)->items)
                    if (o.text.trimmed() == match)
                        return o;
                throw QString("Title not found");
            };
            auto point = [&](QPointF p) {
                const auto origin = v->layoutPages[0].topLeft() - QPointF(v->horizontalScrollBar()->value(),
                                                                          v->verticalScrollBar()->value());
                return (origin + v->visibleFrame(0)->display.map(p) * v->zoom).toPoint();
            };
            const auto original = locate(old);
            ensure(original.stroke.has_value() && original.reason.isEmpty(), "2 Tr title is editable");
            w.sections->setCurrentIndex(2);
            const auto hit = point(original.box.center());
            ensure(v->viewport()->rect().contains(hit),
                   QString("title visible before click at %1% zoom").arg(qRound(v->zoom * 100)));
            QTest::mouseClick(v->viewport(), Qt::LeftButton, Qt::NoModifier, hit);
            ensure(w.editor && w.editor->isVisible() && !w.inspector->isVisible() &&
                       w.editor->input->toPlainText().trimmed() == old,
                   "click opens canvas editor");
            waitPage(0);
            w.grab().save(folder + "/stroke-edit.png");
            QApplication::clipboard()->setText(replacement);
            QTest::keyClick(w.editor->input, Qt::Key_A, Qt::ControlModifier);
            QTest::keyClick(w.editor->input, Qt::Key_V, Qt::ControlModifier);
            QTest::mouseClick(w.editor->accept, Qt::LeftButton);
            waitPage(0);
            ensure(v->dirty() && unexpected.isEmpty(), "outlined edit applied");
            QTest::keyClick(v, Qt::Key_Z, Qt::ControlModifier);
            waitPage(0);
            ensure(!v->dirty() && locate(old).stroke.has_value(), "outlined undo");
            QTest::keyClick(v, Qt::Key_Y, Qt::ControlModifier);
            waitPage(0);
            ensure(v->dirty() && locate(replacement).stroke.has_value(), "outlined redo");
            QTest::keyClick(v, Qt::Key_S, Qt::ControlModifier);
            ensure(!v->dirty() && readLocal(path) != source, "save outlined title");
            w.closeTab(0);
            w.openFile(path);
            waitPage(0);
            v = w.ready();
            w.activateWindow();
            v->setFocus();
            QTest::qWait(60);
            const auto changed = locate(replacement);
            ensure(changed.stroke && changed.reason.isEmpty() && changed.color == original.color &&
                       changed.stroke->color == original.stroke->color &&
                       qAbs(changed.stroke->width - original.stroke->width) < .0005 &&
                       qAbs(changed.size - original.size) < .005,
                   "reopen preserves stroke, weight, colors and size");
            QTest::keyClick(v, Qt::Key_F, Qt::ControlModifier);
            w.query->setText(old);
            QTest::keyClick(w.query, Qt::Key_Return);
            until([&] { return w.status->text().contains("0 处"); }, "old title absent");
            w.query->setText(replacement);
            QTest::keyClick(w.query, Qt::Key_Return);
            until([&] { return w.results->count() == 1; }, "new title found once");
            w.setTool(Tool::Read);
            QTest::qWait(80);
            auto a = point({changed.box.left() + 2, changed.box.center().y()});
            auto b = point({changed.box.right() - 2, changed.box.center().y()});
            QTest::mousePress(v->viewport(), Qt::LeftButton, Qt::NoModifier, a);
            QTest::mouseMove(v->viewport(), b, 20);
            QTest::mouseRelease(v->viewport(), Qt::LeftButton, Qt::NoModifier, b);
            QApplication::clipboard()->clear();
            QTest::keyClick(v, Qt::Key_C, Qt::ControlModifier);
            ensure(QApplication::clipboard()->text().trimmed() == replacement,
                   "copy new title after reopening");
            w.grab().save(folder + "/stroke-after.png");
            ensure(readLocal(args[3]) == source && unexpected.isEmpty(), "source unchanged and no warning");
            w.closeTab(0);
        } else if (app.arguments().contains("--recover")) {
            w.recover();
            waitPage(0);
            auto v = w.ready();
            bool found = false;
            for (auto& o : v->visibleFrame(0)->items)
                if (o.text == "财务报告 98")
                    found = true;
            ensure(found && v->dirty() && v->path.isEmpty(), "recover after abrupt exit");
            v->saved = v->rev().id;
            w.closeTab(0);
        } else {
            w.grab().save("home.png");
            auto path = QDir::currentPath() + "/testing/编辑副本.pdf";
            QDir().mkpath(folder);
            checkpoint(path, readLocal("source.pdf"));
            w.openFile(path);
            waitPage(0);
            auto v = w.ready();
            ensure(v->count() == 3 && w.outline->count() == 2, "outline and document loaded");
            int beforeZoom = v->visibleFrame(0)->pixels.width();
            w.changeZoom(.7);
            waitPage(0);
            ensure(v->visibleFrame(0)->pixels.width() < beforeZoom, "zoom regenerates page pixels");
            v->fit = 1;
            v->reflow();
            waitPage(0);
            w.sections->setCurrentIndex(2);
            QTest::qWait(100);
            auto point = [&](QPointF p) {
                auto origin = v->layoutPages[0].topLeft() -
                              QPointF(v->horizontalScrollBar()->value(), v->verticalScrollBar()->value());
                return (origin + v->visibleFrame(0)->display.map(p) * v->zoom).toPoint();
            };
            QTest::mouseClick(v->viewport(), Qt::LeftButton, Qt::NoModifier, point({90, 599}));
            ensure(w.editor && w.editor->isVisible() && !w.inspector->isVisible() &&
                       w.editor->input->toPlainText() == "Original 2026",
                   "click existing text");
            waitPage(0);
            w.grab().save("edit.png");
            QApplication::clipboard()->setText("财务报告 98");
            QTest::keyClick(w.editor->input, Qt::Key_A, Qt::ControlModifier);
            QTest::keyClick(w.editor->input, Qt::Key_V, Qt::ControlModifier);
            QTest::mouseClick(w.editor->accept, Qt::LeftButton);
            until([&] { return !v->busy; }, "finish edit");
            waitPage(0);
            ensure(v->dirty() && QFileInfo::exists(v->recovery), "dirty and checkpoint present");
            if (app.arguments().contains("--crash"))
                std::_Exit(27);
            QTest::keyClick(v, Qt::Key_Z, Qt::ControlModifier);
            waitPage(0);
            ensure(!v->dirty(), "undo Ctrl+Z");
            QTest::keyClick(v, Qt::Key_Y, Qt::ControlModifier);
            waitPage(0);
            ensure(v->dirty(), "redo Ctrl+Y");
            QTest::keyClick(v, Qt::Key_S, Qt::ControlModifier);
            ensure(!v->dirty() && readLocal(path) != readLocal("source.pdf"), "Ctrl+S file changed");
            w.closeTab(0);
            w.openFile(path);
            waitPage(0);
            v = w.ready();
            w.activateWindow();
            v->setFocus();
            QTest::qWait(60);
            ensure(w.isActiveWindow(), "foreground restored after simulated modal save");
            QTest::keyClick(v, Qt::Key_F, Qt::ControlModifier);
            w.query->setText("财务报告");
            QTest::keyClick(w.query, Qt::Key_Return);
            until([&] { return w.results->count() == 1; }, "search new text");
            QTest::qWait(80);
            w.grab().save("search.png");
            w.query->setText("Original");
            QTest::keyClick(w.query, Qt::Key_Return);
            until([&] { return w.status->text().contains(english ? "0 results" : "0 处"); },
                  "search old text zero");
            w.sections->setCurrentIndex(1);
            w.setTool(Tool::Read);
            auto start = point({45, 600}), finish = point({134, 600});
            QTest::mousePress(v->viewport(), Qt::LeftButton, Qt::NoModifier, start);
            QTest::mouseMove(v->viewport(), finish, 25);
            QTest::mouseRelease(v->viewport(), Qt::LeftButton, Qt::NoModifier, finish);
            ensure(v->selection.contains("财务报告"), "drag across glyphs");
            QApplication::clipboard()->clear();
            QTest::keyClick(v, Qt::Key_C, Qt::ControlModifier);
            qInfo() << "clipboard" << QApplication::clipboard()->text();
            ensure(QApplication::clipboard()->text().contains("财务报告"), "mouse selection and Ctrl+C");
            w.markPage();
            ensure(w.favorites->count() == 1, "local bookmark");
            w.mode(Mode::Facing);
            waitPage(1);
            w.setTheme(true);
            QTest::qWait(100);
            w.grab().save("night.png");
            w.mode(Mode::Single);
            v->navigate(2);
            waitPage(2);
            w.openFile("long.pdf");
            waitPage(0);
            ensure(w.tabs->count() == 2 && w.ready()->count() == 1000, "two tabs, 1000 pages");
            w.ready()->navigate(999);
            waitPage(999);
            ensure(!w.ready()->visibleFrame(410), "intermediate page not cached");
            w.closeTab(1);
            waitPage(2);
            w.closeTab(0);
            w.openFile(path);
            until([&] { return w.ready() != nullptr; }, "reopen");
            ensure(w.ready()->page == 2 && w.ready()->bookmarks.contains(0),
                   "reading progress and bookmarks");
            w.closeTab(0);
            ensure(unexpected.isEmpty(), "no unexpected dialog");
        }
        w.close();
    } catch (const QString& err) {
        qCritical() << "FAIL" << err;
        result = 1;
    }
    worker().clear();
    worker().waitForDone();
    return result;
}
