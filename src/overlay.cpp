#include "tasks.h"
#include <qpdf/qpdf-c.h>
namespace studio {
namespace {
struct Document {
    qpdf_data d = qpdf_init();
    ~Document() { qpdf_cleanup(&d); }
    void verify(int status = 0) const {
        check(status == QPDF_SUCCESS && !qpdf_has_error(d) && !qpdf_more_warnings(d),
              "无法安全添加 OCR 资源。", "Could not attach search layer safely.");
    }
    void read(const QByteArray& bytes) {
        qpdf_set_suppress_warnings(d, QPDF_TRUE);
        qpdf_silence_errors(d);
        qpdf_set_attempt_recovery(d, QPDF_FALSE);
        verify(qpdf_read_memory(d, "document", bytes.constData(), bytes.size(), nullptr));
        verify(qpdf_push_inherited_attributes_to_page(d));
    }
    qpdf_oh get(qpdf_oh object, const char* name) const { return qpdf_oh_get_key(d, object, name); }
    void set(qpdf_oh object, const char* name, qpdf_oh value) const {
        qpdf_oh_replace_key(d, object, name, value);
    }
    qpdf_oh stream(const unsigned char* data, size_t size) const {
        auto s = qpdf_oh_new_stream(d);
        qpdf_oh_replace_stream_data(d, s, data, size, qpdf_oh_new_null(d), qpdf_oh_new_null(d));
        return s;
    }
    qpdf_oh shallow(qpdf_oh dict) const {
        auto fresh = qpdf_oh_new_dictionary(d);
        if (qpdf_oh_is_null(d, dict))
            return fresh;
        check(qpdf_oh_is_dictionary(d, dict), "资源字典异常。", "Malformed resources.");
        qpdf_oh_begin_dict_key_iter(d, dict);
        while (qpdf_oh_dict_more_keys(d)) {
            QByteArray key(qpdf_oh_dict_next_key(d));
            set(fresh, key.constData(), get(dict, key.constData()));
        }
        return fresh;
    }
    qpdf_oh form(int index) const {
        auto page = qpdf_get_page_n(d, index);
        unsigned char* data = nullptr;
        size_t len = 0;
        int rc = qpdf_oh_get_page_content_data(d, page, &data, &len);
        if (rc != QPDF_SUCCESS || !data || !len) {
            if (data)
                qpdf_oh_free_buffer(&data);
            throw tr2("OCR 内容流读取失败。", "Cannot read OCR layer.");
        }
        auto result = stream(data, len);
        qpdf_oh_free_buffer(&data);
        verify(rc);
        auto dict = qpdf_oh_get_dict(d, result);
        set(dict, "/Type", qpdf_oh_new_name(d, "/XObject"));
        set(dict, "/Subtype", qpdf_oh_new_name(d, "/Form"));
        set(dict, "/BBox", get(page, "/MediaBox"));
        set(dict, "/Resources", get(page, "/Resources"));
        verify();
        return result;
    }
};
} // namespace
// The isolated Form owns all OCR font resources. Preserve the original page
// streams verbatim and prepend the invisible form in the default coordinate system.
QByteArray attachLayers(const QByteArray& source, const QByteArray& layers, const QList<int>& pageIds) {
    Document donor, output;
    donor.read(layers);
    output.read(source);
    auto d = output.d;
    for (int i = 0; i < pageIds.size(); ++i) {
        auto page = qpdf_get_page_n(d, pageIds[i]);
        auto resources = output.shallow(output.get(page, "/Resources"));
        auto forms = output.shallow(output.get(resources, "/XObject"));
        QByteArray name = "/StudioText";
        int n = 0;
        while (qpdf_oh_has_key(d, forms, name.constData()))
            name = "/StudioText" + QByteArray::number(++n);
        auto form = qpdf_oh_copy_foreign_object(d, donor.d, donor.form(i));
        output.set(forms, name.constData(), form);
        output.set(resources, "/XObject", forms);
        output.set(page, "/Resources", resources);
        auto original = output.get(page, "/Contents");
        auto contents = qpdf_oh_new_array(d);
        QByteArray draw = "q " + name + " Do Q\n";
        qpdf_oh_append_item(
            d, contents,
            output.stream(reinterpret_cast<const unsigned char*>(draw.constData()), draw.size()));
        if (qpdf_oh_is_array(d, original)) {
            auto count = qpdf_oh_get_array_n_items(d, original);
            for (int j = 0; j < count; ++j)
                qpdf_oh_append_item(d, contents, qpdf_oh_get_array_item(d, original, j));
        } else if (qpdf_oh_is_stream(d, original))
            qpdf_oh_append_item(d, contents, original);
        else
            check(qpdf_oh_is_null(d, original), "页面内容流异常。", "Malformed page contents.");
        output.set(page, "/Contents", contents);
        donor.verify();
        output.verify();
        qpdf_oh_release_all(d);
        qpdf_oh_release_all(donor.d);
    }
    output.verify(qpdf_init_write_memory(d));
    qpdf_set_decode_level(d, qpdf_dl_none);
    output.verify(qpdf_write(d));
    const auto size = qpdf_get_buffer_length(d);
    check(size && size <= 1073741824ull, "输出大小超出限制。", "Output size exceeded.");
    return QByteArray(reinterpret_cast<const char*>(qpdf_get_buffer(d)), size);
}
} // namespace studio
