#include "window.h"
using namespace studio;
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setOrganizationName("PDFStudioOpen");
    app.setApplicationName("PDF Studio");
    app.setApplicationVersion("0.3.0");
    app.setStyle("Fusion");
    app.setWindowIcon(QIcon(":/studio.ico"));
    english = QSettings().value("english", false).toBool();
    Library pdf;
    worker().setMaxThreadCount(1);
    worker().setExpiryTimeout(15000);
    Studio window;
    window.show();
    auto args = app.arguments().mid(1);
    QTimer::singleShot(0, &window, [&] {
        window.recover();
        for (auto file : args)
            if (file.endsWith(".pdf", Qt::CaseInsensitive) && QFileInfo(file).isFile())
                window.openFile(file);
    });
    int result = app.exec();
    worker().clear();
    worker().waitForDone();
    return result;
}
