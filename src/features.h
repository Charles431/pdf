#pragma once
#include "document.h"
#include <QPolygonF>
namespace studio {
struct Outline {
    int page, depth;
    QString title;
};
struct Info {
    QList<QSizeF> sizes;
    QList<Outline> outline;
    QString readOnly;
    bool copy = true;
};
struct Glyph {
    char32_t code;
    QRectF rect;
};
struct Hit {
    int page;
    QString context;
    QList<QRectF> rects;
};
struct Mark {
    int index = -1, type = 0;
    QRectF box;
    QColor color;
    QString note;
    QPolygonF stroke;
    bool arrow = false;
    float size = 16;
    QString font;
    MathMode mode = MathMode::Auto;
    QPointF anchor;
    double leading = 0;
    bool owned = false;
};
struct Interaction {
    QRectF area;
    QImage underlay, foreground;
};
Interaction isolate(const Source& source, int page, QSize pixels, int index, QRectF displayRect,
                    bool annotation);
struct Frame {
    QImage pixels;
    QTransform display;
    QList<Glyph> glyphs;
    QList<Object> items;
    QList<Mark> marks;
};
Info inspect(const Pdf& pdf);
Frame frame(const Pdf& pdf, int page, QSize pixels);
QList<Hit> search(const Pdf& pdf, int start, int end, const QString& word, int cap = 2000);
QList<Mark> marks(FPDF_PAGE page);
QByteArray annotate(const Source& src, int page, const Mark& mark, bool erase = false);
enum class PageOp { Remove, Blank, Rotate, Import, Move, Extract };
struct Pages {
    PageOp op;
    int at = 0, target = 0;
    QList<int> indices;
    Source other;
};
QByteArray pages(const Source& src, const Pages& edit);
QByteArray blank();
QList<int> parseRange(const QString& ranges, int count);
QByteArray readLocal(const QString& path);
QByteArray digest(const QByteArray& bytes);
void safeSave(const QString& path, const Source& data, const QByteArray& expected = {}, bool backup = false);
void checkpoint(const QString& path, const QByteArray& bytes);
} // namespace studio
