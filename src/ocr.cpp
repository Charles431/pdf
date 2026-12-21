#include "tasks.h"
#include <tesseract/baseapi.h>
#include <tesseract/resultiterator.h>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <cmath>

namespace studio {
namespace {
using namespace tesseract;
bool readModel(const char* name, std::vector<char>* data) {
    const QString path = QString::fromUtf8(name);
    const QString file = QFileInfo(path).fileName();
    if (file != "chi_sim.traineddata" && file != "eng.traineddata")
        return false;
    QFile input(path);
    if (!input.open(QFile::ReadOnly) || input.size() < 1024 || input.size() > 64000000)
        return false;
    data->resize(size_t(input.size()));
    return input.read(data->data(), data->size()) == qint64(data->size());
}
void setup(TessBaseAPI& api, const QString& languages, const QString& folder) {
    check(QStringList{"chi_sim", "eng", "chi_sim+eng"}.contains(languages), "不支持这种语言。",
          "Unknown language.");
    const auto root = QDir(folder).absolutePath() + "/";
    for (const auto& lang : languages.split('+'))
        if (!QFileInfo(root + lang + ".traineddata").isFile())
            throw tr2("请先导入语言模型 ", "Import the language model first: ") + lang + ".traineddata";
    check(!api.Init(root.toUtf8().constData(), 0, languages.toLatin1().constData(), OEM_LSTM_ONLY, nullptr, 0,
                    nullptr, nullptr, false, readModel),
          "OCR 初始化失败，请检查语言模型。", "OCR initialization failed. Check language files.");
    std::vector<std::string> loaded;
    api.GetLoadedLanguagesAsVector(&loaded);
    for (const auto& lang : languages.split('+'))
        check(std::find(loaded.begin(), loaded.end(), lang.toStdString()) != loaded.end(),
              "语言模型加载不完整，请检查模型。", "Missing or invalid OCR model.");
    api.SetPageSegMode(PSM_AUTO);
}
QString packed(QString s) {
    return s.remove(QRegularExpression("\\s+"));
}
// A printed page number alone should not suppress OCR for a full-page scan.
// Only crop the input raster for recognition. The PDF page is never cropped.
QRectF scanArea(FPDF_PAGE page, QSizeF size) {
    QRectF body(QPointF(), size);
    const auto display = toDisplay(page);
    Text t(FPDFText_LoadPage(page));
    const int count = FPDFText_CountChars(t.get());
    int letters = 0;
    for (int i = 0; i < count; ++i) {
        if (FPDFText_IsGenerated(t.get(), i) != 0 || FPDFText_HasUnicodeMapError(t.get(), i) != 0)
            continue;
        auto c = FPDFText_GetUnicode(t.get(), i);
        if (!QChar::isLetterOrNumber(char32_t(c)))
            continue;
        double l, r, b, top;
        if (!FPDFText_GetCharBox(t.get(), i, &l, &r, &b, &top) || r <= l || top <= b)
            continue;
        auto rect = display.mapRect(QRectF(l, b, r - l, top - b));
        if (!QRectF(QPointF(), size).intersects(rect))
            continue;
        if (++letters > 24)
            return {};
        if (rect.bottom() < size.height() * .10)
            body.setTop(qMax(body.top(), rect.bottom() + 2));
        else if (rect.top() > size.height() * .90)
            body.setBottom(qMin(body.bottom(), rect.top() - 2));
        else
            return {};
    }
    if (!letters)
        return body;
    for (int i = 0; i < FPDFPage_CountObjects(page); ++i) {
        auto obj = FPDFPage_GetObject(page, i);
        if (FPDFPageObj_GetType(obj) != FPDF_PAGEOBJ_IMAGE)
            continue;
        auto intersection = display.mapRect(bounds(obj)).intersected(body);
        if (intersection.width() * intersection.height() > .5 * body.width() * body.height())
            return body;
    }
    return {};
}
struct PageResult {
    QList<RecognizedLine> lines;
    QString text;
    int confidence = 0;
};
PageResult scan(TessBaseAPI& engine, const QImage& pixels, QSizeF size) {
    PageResult out;
    auto gray = pixels.convertToFormat(QImage::Format_Grayscale8);
    check(!gray.isNull(), "灰度图转换失败。", "Cannot prepare grayscale image.");
    engine.SetImage(gray.constBits(), gray.width(), gray.height(), 1, gray.bytesPerLine());
    engine.SetSourceResolution(qBound(70, qRound(gray.width() * 72. / size.width()), 600));
    engine.SetPageSegMode(PSM_AUTO);
    check(engine.Recognize(nullptr) == 0, "OCR 引擎返回错误。", "OCR engine returned an error.");
    if (engine.MeanTextConf() == 0) {
        engine.SetPageSegMode(PSM_SPARSE_TEXT);
        engine.SetImage(gray.constBits(), gray.width(), gray.height(), 1, gray.bytesPerLine());
        engine.SetSourceResolution(qBound(70, qRound(gray.width() * 72. / size.width()), 600));
        check(engine.Recognize(nullptr) == 0, "稀疏文字识别失败。", "Sparse OCR failed.");
    }
    out.confidence = engine.MeanTextConf();
    std::unique_ptr<ResultIterator> it(engine.GetIterator());
    if (!it)
        return out;
    do {
        int x, y, right, bottom;
        if (!it->BoundingBox(RIL_TEXTLINE, &x, &y, &right, &bottom) || x >= right || y >= bottom)
            continue;
        std::unique_ptr<char[]> raw(it->GetUTF8Text(RIL_TEXTLINE));
        QString line = QString::fromUtf8(raw.get()).simplified();
        // Chinese word boundaries in the recognizer are not literal spaces.
        line.remove(QRegularExpression("(?<=\\p{Han}) +(?=\\p{Han})"));
        if (line.isEmpty())
            continue;
        check(line.size() <= 4096 && out.text.size() < 250000, "识别结果过长。", "Excessive OCR result.");
        const double sx = size.width() / gray.width(), sy = size.height() / gray.height();
        out.lines.append({line, QRectF(x * sx, y * sy, (right - x) * sx, (bottom - y) * sy)});
        out.text += line + "\n";
    } while (it->Next(RIL_TEXTLINE));
    return out;
}
} // namespace
TaskOutput recognize(Pdf& input, const QList<int>& pages, QString languages, const QString& directory) {
    TaskOutput result;
    std::unique_ptr<tesseract::TessBaseAPI> engine;
    Doc target(FPDF_CreateNewDocument());
    check(bool(target), "无法创建 OCR 文档。", "Cannot create OCR document.");
    QList<int> pageIds;
    QMap<int, QByteArray> expected;
    int done = 0;
    for (int i : pages) {
        auto p = input.page(i);
        QJsonObject status{{"page", i + 1}, {"done", ++done}, {"total", pages.size()}};
        auto pageSize = QSizeF(FPDF_GetPageWidthF(p.get()), FPDF_GetPageHeightF(p.get()));
        auto area = scanArea(p.get(), pageSize);
        if (area.isEmpty()) {
            ++result.skipped;
            status["skip"] = true;
            reportTask(status);
            continue;
        }
        if (!engine) {
            engine = std::make_unique<tesseract::TessBaseAPI>();
            setup(*engine, languages, directory);
        }
        const auto size = rasterSize(p.get(), 300);
        auto pixels = input.render(i, size, false);
        if (area.size() != pageSize) {
            auto part =
                QTransform::fromScale(size.width() / pageSize.width(), size.height() / pageSize.height())
                    .mapRect(area)
                    .toAlignedRect();
            pixels = pixels.copy(part.intersected(pixels.rect()));
        }
        auto read = scan(*engine, pixels, area.size());
        for (auto& line : read.lines)
            line.box.translate(area.topLeft());
        engine->Clear();
        status["confidence"] = read.confidence;
        status["text"] = read.text;
        if (read.lines.isEmpty() || read.confidence < 65) {
            status["warning"] = true;
            ++result.warnings;
        }
        reportTask(status);
        if (read.lines.isEmpty())
            continue;
        addSearchLayer(target.get(), p.get(), pageIds.size(), read.lines);
        pageIds.append(i);
        expected.insert(i, digest(packed(read.text + pageText(p.get())).toUtf8()));
        ++result.changed;
    }
    engine.reset();
    if (!result.changed) {
        check(result.skipped == pages.size(), "未识别到文字，请检查图像方向、清晰度和语言。",
              "No text recognized. Check orientation, clarity and language.");
        return result;
    }
    reportTask({{"checking", true}});
    result.data = attachLayers(input.src.bytes, serialize(target.get()), pageIds);
    target.reset();
    Pdf saved({result.data});
    saved.editable();
    check(saved.count == input.count, "OCR 页数不符。", "OCR page count changed.");
    for (auto it = expected.cbegin(); it != expected.cend(); ++it) {
        int i = it.key();
        auto p = saved.page(i);
        auto sz = rasterSize(p.get(), 115);
        check(input.render(i, sz) == saved.render(i, sz), "OCR 改变页面外观，已取消导出。",
              "OCR changed the visible page. Export stopped.");
        check(digest(packed(pageText(p.get())).toUtf8()) == it.value(), "重开后识别文字不一致，已取消导出。",
              "Search layer did not round-trip. Export stopped.");
    }
    return result;
}
} // namespace studio
