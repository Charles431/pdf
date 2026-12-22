#pragma once
#include "document.h"
#include <QPainterPath>
namespace studio {
// Coordinates in PDF points relative to the first baseline, y down.
struct Prose {
    QString text;
    QPointF origin;
};
struct Composition {
    QPainterPath math, prose;
    QList<Prose> runs;
    QRectF box;
    bool rich = false;
    QPainterPath outlines() const;
};
Composition compose(const QString& text, double size, MathMode mode = MathMode::Auto, QString font = {},
                    double leading = 0, double available = 0);
QByteArray encodeStyle(const QString& text, const QString& font, double size, QColor color, MathMode mode,
                       double leading);
bool decodeStyle(QByteArray bytes, Object& o);
bool readComposition(FPDF_PAGEOBJECT object, Object& result);
QString pathStream(const QPainterPath& path, QColor color);
} // namespace studio
