#pragma once
#include "features.h"
#include <QJsonObject>

namespace studio {
struct RecognizedLine {
    QString text;
    QRectF box; // upright page points
};
void addSearchLayer(FPDF_DOCUMENT layers, FPDF_PAGE source, int index, const QList<RecognizedLine>& lines);
QByteArray attachLayers(const QByteArray& source, const QByteArray& layers, const QList<int>& pageIds);
void reportTask(QJsonObject data);
QSize rasterSize(FPDF_PAGE page, int dpi);
struct TaskOutput {
    QByteArray data;
    int changed = 0;
    int skipped = 0;
    int warnings = 0;
    int images = 0;
};
TaskOutput recognize(Pdf& input, const QList<int>& pages, QString languages, const QString& directory);
TaskOutput compressPdf(Pdf& input, int preset);
} // namespace studio
