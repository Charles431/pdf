#include "tasks.h"
#include <qpdf/qpdf-c.h>
#include <QBuffer>
#include <QSet>
#include <cmath>
namespace studio {
namespace {
struct Profile {
    int dpi, quality, maxError;
};
constexpr Profile profiles[] = {{260, 92, 4}, {170, 81, 8}, {110, 62, 14}};
struct Buffer {
    unsigned char* pixels = nullptr;
    ~Buffer() {
        if (pixels)
            qpdf_oh_free_buffer(&pixels);
    }
};
class Optimizer {
    qpdf_data doc = qpdf_init();
    QSet<int> visited;
    const Profile profile;
    int cap;
    void requireOk(int status = 0) {
        check(!(status & QPDF_ERRORS) && !qpdf_has_error(doc) && !qpdf_more_warnings(doc),
              "PDF 资源结构异常，已取消压缩。", "Unsupported or damaged PDF resources. Compression stopped.");
    }
    qpdf_oh key(qpdf_oh dict, const char* name) { return qpdf_oh_get_key(doc, dict, name); }
    int integer(qpdf_oh dict, const char* name) {
        int value = 0;
        return qpdf_oh_get_value_as_int(doc, key(dict, name), &value) ? value : 0;
    }
    void optimize(qpdf_oh stream, qpdf_oh dict) {
        // Keep masks, alternate color spaces, custom decoding and transparency intact.
        for (auto name : {"/ImageMask", "/SMask", "/Mask", "/Decode", "/Alternates", "/SMaskInData", "/F",
                          "/DecodeParms"})
            if (qpdf_oh_has_key(doc, dict, name))
                return;
        const int w = integer(dict, "/Width"), h = integer(dict, "/Height"),
                  length = integer(dict, "/Length");
        if (w < 64 || h < 64 || qint64(w) * h > 32000000 || length < 2048 ||
            integer(dict, "/BitsPerComponent") != 8)
            return;
        auto color = key(dict, "/ColorSpace");
        const bool gray = qpdf_oh_is_name_and_equals(doc, color, "/DeviceGray");
        if (!gray && !qpdf_oh_is_name_and_equals(doc, color, "/DeviceRGB"))
            return;
        auto filter = key(dict, "/Filter");
        for (auto name : {"/JPXDecode", "/JBIG2Decode", "/CCITTFaxDecode", "/Crypt"})
            if (qpdf_oh_is_or_has_name(doc, filter, name))
                return;
        const bool jpeg = qpdf_oh_is_or_has_name(doc, filter, "/DCTDecode");
        if (jpeg && profile.quality >= 90 && qMax(w, h) <= cap)
            return;
        Buffer buffer;
        size_t size = 0;
        QPDF_BOOL decoded = 0;
        requireOk(qpdf_oh_get_stream_data(doc, stream, qpdf_dl_all, &decoded, &buffer.pixels, &size));
        if (!buffer.pixels || (!decoded && !qpdf_oh_is_null(doc, filter)))
            return;
        int stride = w * (gray ? 1 : 3);
        if (size != size_t(stride) * h)
            return;
        QImage image(buffer.pixels, w, h, stride, gray ? QImage::Format_Grayscale8 : QImage::Format_RGB888);
        if (image.isNull())
            return;
        QByteArray lossless;
        if (!jpeg)
            lossless = qCompress(buffer.pixels, int(size), 9).mid(4);
        const bool downsample = qMax(w, h) > cap * 1.12;
        if (downsample)
            image = image.scaled(cap, cap, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QByteArray encoded;
        QBuffer sink(&encoded);
        if (!sink.open(QIODevice::WriteOnly) || !image.save(&sink, "JPEG", profile.quality))
            return;
        // Prefer a lossless representation for sparse scans and diagrams.
        bool preserve = !lossless.isEmpty() &&
                        (lossless.size() <= encoded.size() * 1.12 || lossless.size() * 48 < qint64(size));
        const auto& bytes = preserve ? lossless : encoded;
        if (bytes.isEmpty() || bytes.size() >= length * .98)
            return;
        if (!preserve) {
            qpdf_oh_replace_key(doc, dict, "/Width", qpdf_oh_new_integer(doc, image.width()));
            qpdf_oh_replace_key(doc, dict, "/Height", qpdf_oh_new_integer(doc, image.height()));
        }
        qpdf_oh_replace_stream_data(
            doc, stream, reinterpret_cast<const unsigned char*>(bytes.constData()), bytes.size(),
            qpdf_oh_new_name(doc, preserve ? "/FlateDecode" : "/DCTDecode"), qpdf_oh_new_null(doc));
        requireOk();
        ++modified;
    }
    void traverse(qpdf_oh resources, int depth) {
        if (depth > 12 || !qpdf_oh_is_dictionary(doc, resources))
            return;
        auto entries = key(resources, "/XObject");
        if (!qpdf_oh_is_dictionary(doc, entries))
            return;
        // qpdf has one active dictionary iterator. Collect names before recursion.
        QList<QByteArray> names;
        qpdf_oh_begin_dict_key_iter(doc, entries);
        while (qpdf_oh_dict_more_keys(doc))
            names.append(qpdf_oh_dict_next_key(doc));
        for (auto& name : names) {
            auto stream = key(entries, name.constData());
            if (!qpdf_oh_is_stream(doc, stream))
                continue;
            int id = qpdf_oh_get_object_id(doc, stream);
            if (!id || visited.contains(id))
                continue;
            visited.insert(id);
            auto dict = qpdf_oh_get_dict(doc, stream), type = key(dict, "/Subtype");
            if (qpdf_oh_is_name_and_equals(doc, type, "/Image"))
                optimize(stream, dict);
            else if (qpdf_oh_is_name_and_equals(doc, type, "/Form"))
                traverse(key(dict, "/Resources"), depth + 1);
        }
    }

  public:
    int modified = 0;
    Optimizer(Profile p, double longest) : profile(p), cap(qMax(512, qRound(longest * p.dpi / 72.))) {}
    ~Optimizer() { qpdf_cleanup(&doc); }
    QByteArray run(const QByteArray& source, int count) {
        qpdf_silence_errors(doc);
        qpdf_set_suppress_warnings(doc, QPDF_TRUE);
        qpdf_set_attempt_recovery(doc, QPDF_FALSE);
        requireOk(qpdf_read_memory(doc, "document", source.constData(), source.size(), nullptr));
        requireOk(qpdf_push_inherited_attributes_to_page(doc));
        check(qpdf_get_num_pages(doc) == count, "页数解析不一致。", "Page count mismatch.");
        for (int i = 0; i < count; ++i) {
            auto page = qpdf_get_page_n(doc, i);
            traverse(key(page, "/Resources"), 0);
            requireOk();
            qpdf_oh_release_all(doc);
            if (i % 4 == 0 || i == count - 1)
                reportTask({{"done", i + 1}, {"total", count * 2}, {"page", i + 1}});
        }
        requireOk(qpdf_init_write_memory(doc));
        qpdf_set_preserve_unreferenced_objects(doc, QPDF_FALSE);
        qpdf_set_object_stream_mode(doc, qpdf_o_generate);
        qpdf_set_compress_streams(doc, QPDF_TRUE);
        qpdf_set_decode_level(doc, qpdf_dl_generalized);
        requireOk(qpdf_write(doc));
        auto size = qpdf_get_buffer_length(doc);
        check(size > 0 && size <= 1073741824ull, "压缩结果大小异常。", "Invalid compressed size.");
        return QByteArray(reinterpret_cast<const char*>(qpdf_get_buffer(doc)), size);
    }
};
void compare(const Pdf& a, const Pdf& b, int i, int limit) {
    auto p = a.page(i), q = b.page(i);
    check(FPDF_GetPageWidthF(p.get()) == FPDF_GetPageWidthF(q.get()) &&
              FPDF_GetPageHeightF(p.get()) == FPDF_GetPageHeightF(q.get()) &&
              FPDFPage_GetRotation(p.get()) == FPDFPage_GetRotation(q.get()) &&
              FPDFPage_GetAnnotCount(p.get()) == FPDFPage_GetAnnotCount(q.get()) &&
              pageText(p.get()) == pageText(q.get()),
          "页面、批注或文字校验失败。", "Page, annotation or text verification failed.");
    auto sz = QSizeF(FPDF_GetPageWidthF(p.get()), FPDF_GetPageHeightF(p.get()))
                  .scaled({720, 720}, Qt::KeepAspectRatio)
                  .toSize()
                  .expandedTo({1, 1});
    auto before = a.render(i, sz), after = b.render(i, sz);
    qint64 diff = 0;
    for (int y = 0; y < sz.height(); ++y) {
        auto s = before.constScanLine(y), t = after.constScanLine(y);
        for (int x = 0; x < before.bytesPerLine(); ++x)
            diff += qAbs(int(s[x]) - t[x]);
    }
    check(diff <= qint64(sz.width()) * sz.height() * 3 * limit, "对比发现页面变化太大，请改用高质量。",
          "Large visual change detected. Try high quality.");
}
} // namespace
TaskOutput compressPdf(Pdf& input, int preset) {
    auto info = inspect(input);
    double longest = 0;
    for (auto sz : info.sizes)
        longest = std::max({longest, sz.width(), sz.height()});
    TaskOutput result;
    {
        Optimizer optimizer(profiles[preset], longest);
        result.data = optimizer.run(input.src.bytes, input.count);
        result.images = optimizer.modified;
    }
    if (result.data.size() >= input.src.bytes.size())
        return result;
    Pdf saved({result.data});
    saved.editable();
    auto updated = inspect(saved);
    check(input.count == saved.count && updated.outline.size() == info.outline.size(),
          "压缩后页数或目录发生变化。", "Page or outline count changed.");
    for (int i = 0; i < info.outline.size(); ++i)
        check(info.outline[i].page == updated.outline[i].page &&
                  info.outline[i].title == updated.outline[i].title,
              "目录校验失败。", "Outline verification failed.");
    for (int i = 0; i < input.count; ++i) {
        compare(input, saved, i, profiles[preset].maxError);
        if (i % 4 == 0 || i == input.count - 1)
            reportTask({{"done", input.count + i + 1}, {"total", input.count * 2}, {"page", i + 1}});
    }
    result.changed = input.count;
    return result;
}
} // namespace studio
