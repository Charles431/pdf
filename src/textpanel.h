#pragma once
#include "formula.h"
#include <QtWidgets>
namespace studio {
class View;
class Studio;
class TextPanel : public QFrame {
  public:
    TextPanel(Studio* window, View* view, const Change& initial, bool annotation, bool creating);
    QPlainTextEdit* input;
    QComboBox *family, *mode;
    QDoubleSpinBox *points, *leading;
    QPushButton *accept, *ink, *remove;
    QLabel* feedback;
    QTransform toPage;
    bool sourceMode = false;
    QColor color;
    Change value() const;
    bool modified() const;
    void arrange();
    void refresh();
    View* view;
    Change initial;
    bool annotation, creating;
    Composition layoutData;
    bool valid = false;
    QPointF anchor;

  private:
    Studio* window;
};
} // namespace studio
