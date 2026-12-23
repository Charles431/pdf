#include "tasks.h"
#include <QGuiApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QImageWriter>
#include <QImageReader>
#include <QSaveFile>
#include <QSet>
#include <cmath>
#include <cstdio>

namespace studio {
void reportTask(QJsonObject obj) {
    const auto bytes = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    fwrite(bytes.constData(), 1, bytes.size(), stdout);
    fputc('\n', stdout);
    fflush(stdout);
}
QSize rasterSize(FPDF_PAGE page, int dpi) {
    double w = FPDF_GetPageWidthF(page), h = FPDF_GetPageHeightF(page);
    check(w > 0 && h > 0 && w <= 100000 && h <= 100000, "页尺寸异常。", "Invalid page size.");
    double ratio = std::min({dpi / 72., std::sqrt(15500000. / (w * h)), 14000. / std::max(w, h)});
    return {qMax(1, qRound(w * ratio)), qMax(1, qRound(h * ratio))};
}
static QList<int> selectedPages(const QString& range, int count) {
    QList<int> pages;
    if (range == "all") {
        for (int i = 0; i < count; ++i)
            pages.append(i);
    } else {
        QSet<int> seen;
        for (int i : parseRange(range, count)) {
            if (!seen.contains(i))
                pages.append(i);
            seen.insert(i);
        }
    }
    return pages;
}
static qint64 images(Pdf& pdf, const QList<int>& pages, const QString& folder, int dpi, const QString& ext) {
    check((dpi == 96 || dpi == 150 || dpi == 300) && QDir().mkdir(folder), "图片输出目录已存在或无法创建。",
          "Image directory exists or cannot be created.");
    qint64 bytes = 0;
    int count = 0;
    for (int i : pages) {
        const auto sz = rasterSize(pdf.page(i).get(), dpi);
        const auto img = pdf.render(i, sz);
        const auto name = QDir(folder).filePath(QString("%1.").arg(i + 1, 5, 10, QChar('0')) + ext);
        QSaveFile file(name);
        check(file.open(QIODevice::WriteOnly) &&
                  img.save(&file, ext == "png" ? "PNG" : "JPEG", ext == "png" ? -1 : 92) && file.commit() &&
                  QImageReader(name).size() == sz,
              "导出图片失败。", "Image export failed.");
        bytes += QFileInfo(name).size();
        reportTask({{"done", ++count}, {"total", pages.size()}, {"page", i + 1}});
    }
    return bytes;
}
static void run(const QStringList& args) {
    // All output goes into a private staging directory supplied by the queue.
    check(args.size() == 10 && args[9] == "studio-0.3.2", "后台程序版本或参数不符，请完整解压 0.3.2。",
          "Worker version or arguments mismatch. Extract all files for 0.3.2.");
    english = args[8] == "en";
    const auto kind = args[1], output = args[3], option = args[5];
    QElapsedTimer timer;
    timer.start();
    Pdf input({readLocal(args[2])});
    input.editable();
    auto selected = selectedPages(args[4], input.count);
    check(!QFileInfo::exists(output), "输出路径已被占用。", "Output already exists.");
    reportTask({{"done", 0}, {"total", selected.size()}, {"input", input.src.bytes.size()}});
    TaskOutput result;
    qint64 outSize = 0;
    if (kind == "png" || kind == "jpg") {
        outSize = images(input, selected, output, option.toInt(), kind);
        result.changed = selected.size();
    } else {
        if (kind == "ocr")
            result = recognize(input, selected, option, args[6]);
        else if (kind == "compress") {
            check(args[4] == "all" && QStringList{"0", "1", "2"}.contains(option), "压缩参数异常。",
                  "Invalid preset.");
            result = compressPdf(input, option.toInt());
            if (!result.changed)
                reportTask({{"candidate", result.data.size()}});
            if (result.changed) {
                Pdf preview({result.data});
                int page = qBound(0, args[7].toInt(), input.count - 1);
                auto sz = QSizeF(FPDF_GetPageWidthF(input.page(page).get()),
                                 FPDF_GetPageHeightF(input.page(page).get()))
                              .scaled({1440, 1600}, Qt::KeepAspectRatio)
                              .toSize()
                              .expandedTo({1, 1});
                check(input.render(page, sz).save(output + ".before.png") &&
                          preview.render(page, sz).save(output + ".after.png"),
                      "预览生成失败。", "Could not render preview.");
            }
        } else
            throw tr2("任务类型无效。", "Invalid operation.");
        if (result.changed) {
            outSize = result.data.size();
            safeSave(output, {result.data});
        }
    }
    reportTask({{"finished", true},
                {"input", input.src.bytes.size()},
                {"output", outSize},
                {"changed", result.changed},
                {"skipped", result.skipped},
                {"warnings", result.warnings},
                {"images", result.images},
                {"ms", timer.elapsed()}});
}
} // namespace studio
int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    studio::Library lib;
    try {
        studio::run(app.arguments());
        return 0;
    } catch (const QString& s) {
        studio::reportTask(
            {{"error",
              s == "!password" ? studio::tr2("加密文档仅供阅读。", "Encrypted document is read only.") : s}});
    } catch (...) {
        studio::reportTask(
            {{"error", studio::tr2("任务异常，请检查可用内存。", "Task failed. Check available memory.")}});
    }
    return 1;
}
