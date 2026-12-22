#pragma once
#include <QByteArray>
#include <QColor>
#include <QImage>
#include <QList>
#include <QString>
#include <QTransform>
#include <memory>
#include <optional>
#include <fpdfview.h>
#include <fpdf_doc.h>
#include <fpdf_edit.h>
#include <fpdf_text.h>
#include <fpdf_annot.h>
#include <fpdf_signature.h>
#include <fpdf_save.h>
#include <fpdf_ppo.h>
#include <fpdf_transformpage.h>
namespace studio {
inline bool english = false;
inline QString tr2(const char* cn, const char* en) {
    return QString::fromUtf8(english ? en : cn);
}
inline void check(bool ok, const char* cn, const char* en) {
    if (!ok)
        throw tr2(cn, en);
}
inline auto wide(const QString& s) {
    return reinterpret_cast<FPDF_WIDESTRING>(s.utf16());
}
template <auto Close> struct Closer {
    template <class T> void operator()(T* p) const { Close(p); }
};
template <class T, auto Close> using Handle = std::unique_ptr<std::remove_pointer_t<T>, Closer<Close>>;
using Doc = Handle<FPDF_DOCUMENT, FPDF_CloseDocument>;
using Page = Handle<FPDF_PAGE, FPDF_ClosePage>;
using Text = Handle<FPDF_TEXTPAGE, FPDFText_ClosePage>;
using Obj = Handle<FPDF_PAGEOBJECT, FPDFPageObj_Destroy>;
using Font = Handle<FPDF_FONT, FPDFFont_Close>;
using Annot = Handle<FPDF_ANNOTATION, FPDFPage_CloseAnnot>;
struct Source {
    QByteArray bytes, password;
};
struct Library {
    Library() {
        FPDF_LIBRARY_CONFIG c{};
        c.version = 2;
        FPDF_InitLibraryWithConfig(&c);
    }
    ~Library() { FPDF_DestroyLibrary(); }
};
struct Pdf {
    Source src; // must outlive the handle
    Doc doc;
    int count;
    bool encrypted, signedFile, restricted;
    explicit Pdf(Source data);
    Page page(int i) const;
    void editable() const;
    QImage render(int i, QSize sz, bool annots = true, bool printing = false) const;
};
QByteArray serialize(FPDF_DOCUMENT d);
QString objectText(FPDF_PAGEOBJECT o, FPDF_TEXTPAGE t);
QString pageText(FPDF_PAGE p);
QRectF bounds(FPDF_PAGEOBJECT o);
QTransform toDisplay(FPDF_PAGE p);
// Word often simulates bold text with a second, solid stroke (PDF 2 Tr).
struct TextStroke {
    QColor color;
    float width = 0;
    int join = 0;
    int cap = 0;
    bool operator==(const TextStroke&) const = default;
};
enum class MathMode { Auto, Plain, Formula };
struct Object {
    int index = -1, kind = 0;
    QString text, font, reason;
    QColor color;
    float size = 0;
    FS_MATRIX m{};
    QRectF box;
    std::optional<TextStroke> stroke;
    bool composed = false;
    MathMode mode = MathMode::Auto;
    double leading = 0;
};
QList<Object> objects(FPDF_PAGE p);
enum class Op { Replace, Insert, Remove, Transform, Image };
struct Change {
    Op op = Op::Replace;
    int page = 0, index = -1;
    QString text, font;
    float size = 16;
    QColor color = QColor(28, 47, 68);
    QPointF pos; // baseline in unrotated PDF space, or translation for Transform
    double scale = 1;
    QImage image;
    double width = 160;
    MathMode mode = MathMode::Auto;
    double leading = 0;
};
QByteArray change(const Source& input, const Change& edit);
// splitAt == 0 joins the following aligned run. Leading is in local text points.
QByteArray reshapeText(const Source& input, int page, int index, int splitAt, double leading = 0);
} // namespace studio
