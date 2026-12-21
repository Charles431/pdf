#include "window.h"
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
        QTimer answer;
        answer.setInterval(40);
        QObject::connect(&answer, &QTimer::timeout, &w, [&] {
            for (auto obj : QApplication::topLevelWidgets()) {
                auto box = qobject_cast<QMessageBox*>(obj);
                if (!box || !box->isVisible())
                    continue;
                qInfo().noquote() << "dialog" << box->text();
                if (box->standardButtons() & QMessageBox::Yes)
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
        if (app.arguments().contains("--stroke")) {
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
            ensure(w.inspector->isVisible() && w.content->text().trimmed() == old, "click opens properties");
            waitPage(0);
            w.grab().save(folder + "/stroke-edit.png");
            QApplication::clipboard()->setText(replacement);
            QTest::keyClick(w.content, Qt::Key_A, Qt::ControlModifier);
            QTest::keyClick(w.content, Qt::Key_V, Qt::ControlModifier);
            QTest::mouseClick(w.apply, Qt::LeftButton);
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
            ensure(w.inspector->isVisible() && w.content->text() == "Original 2026", "click existing text");
            waitPage(0);
            w.grab().save("edit.png");
            QApplication::clipboard()->setText("财务报告 98");
            QTest::keyClick(w.content, Qt::Key_A, Qt::ControlModifier);
            QTest::keyClick(w.content, Qt::Key_V, Qt::ControlModifier);
            QTest::mouseClick(w.apply, Qt::LeftButton);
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
