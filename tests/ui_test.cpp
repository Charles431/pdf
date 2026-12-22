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
    for (auto file : {"msyh.ttc", "msyhbd.ttc", "segoeui.ttf"})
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
        Studio w(folder);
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
        if (app.arguments().contains("--math")) {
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
            paste("$$\\frac{x}$$");
            ensure(!w.editor->valid && w.editor->feedback->isVisible() && !v->dirty(),
                   "invalid syntax retained");
            paste(R"(方程 \(x^2=9\))");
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
            w.grab().save("math-final.png");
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
            dialog->grab().save("ocr.png");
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
            dialog->grab().save("compression.png");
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
