#include "view.h"
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <cmath>
namespace studio {
// All ruler coordinates are logical screen pixels. Page-local guide ordinates
// are kept separately in displayed PDF points, never in document history.
class HorizontalRuler final : public QWidget {
    View* view;
    bool held = false;
    QPointF inCanvas(QMouseEvent* e) const { return view->viewport()->mapFromGlobal(e->globalPosition()); }

  public:
    explicit HorizontalRuler(View* v) : QWidget(v), view(v) {
        setObjectName("horizontalRuler");
        setCursor(Qt::SplitVCursor);
        setToolTip(
            tr2("毫米 · 向页面拖出水平参考线，右键清除。按 Alt 暂停吸附。",
                "Millimeters · Drag onto a page for a guide. Right-click to clear. Alt disables snap."));
    }

  protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        bool dark = palette().color(QPalette::Window).lightness() < 120;
        p.fillRect(rect(), dark ? QColor("#151b23") : QColor("#e2e8ef"));
        if (!view->count())
            return;
        auto font = p.font();
        font.setPixelSize(10);
        p.setFont(font);
        const double mm = 72. / 25.4 * view->zoom;
        double step = 1;
        for (double factor : {1., 2., 5., 10., 20., 50., 100., 200., 500.}) {
            step = factor;
            if (mm * step >= 42)
                break;
        }
        for (auto page : view->rulerSpans()) {
            p.save();
            p.setClipRect(page);
            p.fillRect(page, dark ? QColor("#344151") : QColor("#fbfcfd"));
            p.setPen(dark ? QColor("#c4cdd8") : QColor("#617587"));
            p.drawLine(page.topLeft(), page.bottomLeft());
            p.drawLine(page.topRight(), page.bottomRight());
            const int subdivisions = step * mm >= 60 ? 10 : 5;
            const double gap = mm * step / subdivisions;
            int start = qMax(0, int(std::floor(-page.left() / gap)));
            auto last = int(std::ceil((qMin(page.right(), double(width())) - page.left()) / gap));
            for (int j = start; j <= last; ++j) {
                auto x = page.left() + j * gap;
                bool major = j % subdivisions == 0;
                double len = major ? 9 : (subdivisions == 10 && j % 5 == 0) ? 6 : 3;
                p.drawLine(QPointF(x, height() - len), QPointF(x, height()));
                if (major) {
                    auto label = j ? QString::number(j / subdivisions * step) : QString("0 mm");
                    p.drawText(QRectF(x + (j ? -15 : 3), 0, 31, 15),
                               j ? Qt::AlignCenter : Qt::AlignLeft | Qt::AlignVCenter, label);
                }
            }
            p.restore();
        }
        double x = view->pointerX;
        if (x >= 0 && x < width()) {
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(QColor("#079786"), 1.3));
            p.setBrush(QColor("#079786"));
            p.drawLine(QPointF(x, 2), QPointF(x, height() - 4));
            p.drawPolygon(QPolygonF{{x - 4., height() - 7.}, {x + 4., height() - 7.}, {x, height() - 2.}});
        }
    }
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::RightButton) {
            view->guides.clear();
            view->viewport()->update();
            return;
        }
        held = e->button() == Qt::LeftButton;
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (!held)
            return;
        view->guideCursor = inCanvas(e);
        view->pointerX = view->guideCursor.x();
        view->viewport()->update();
        update();
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (!held)
            return;
        held = false;
        auto point = inCanvas(e);
        int i = view->hitPage(point);
        if (i >= 0) {
            double y = view->local(point, i).y();
            auto& lines = view->guides[i];
            if (lines.size() < 64 && std::none_of(lines.cbegin(), lines.cend(),
                                                  [&](double k) { return qAbs(k - y) * view->zoom < 3; }))
                lines.append(y);
        }
        view->guideCursor = {-1, -1};
        view->viewport()->update();
    }
};
void View::setRuler(bool show) {
    if (!ruler)
        ruler = new HorizontalRuler(this);
    setViewportMargins(0, show ? 26 : 0, 0, 0);
    ruler->setVisible(show);
    syncRuler();
    viewport()->update();
}
void View::syncRuler() {
    if (!ruler || ruler->isHidden())
        return;
    ruler->setGeometry(viewport()->x(), 0, viewport()->width(), 26);
    ruler->raise();
    ruler->update();
}
QList<QRectF> View::rulerSpans() const {
    QList<QRectF> out;
    if (!count() || layoutPages.isEmpty())
        return out;
    int row = page;
    if (mode != Mode::Single) {
        auto cursor = offset().y() + viewport()->height() * .34;
        auto it = std::lower_bound(layoutPages.cbegin(), layoutPages.cend(), cursor,
                                   [](auto r, double y) { return r.top() < y; });
        row = qMax(0, int(it - layoutPages.cbegin()) - 1);
        if (mode == Mode::Facing)
            row = row / 2 * 2;
    }
    for (int i = row; i < qMin(count(), row + (mode == Mode::Facing ? 2 : 1)); ++i) {
        auto r = layoutPages.value(i);
        out.append(QRectF(r.left() - offset().x(), 0, r.width(), 26));
    }
    return out;
}
QPointF View::snap(QPointF pt, int i, Qt::KeyboardModifiers mods, bool movingObject) const {
    if (!ruler || ruler->isHidden() || (mods & Qt::AltModifier) || !guides.contains(i) ||
        tool == Tool::Read || tool == Tool::Ink)
        return pt;
    QList<double> anchors{pt.y()};
    if (tool == Tool::Edit || tool == Tool::Pick) {
        auto f = visibleFrame(i);
        if (!f || !movingObject || track.isEmpty() || (selected.index < 0 && marked.index < 0) ||
            QLineF(track.first(), pt).length() * zoom <= 4)
            return pt;
        auto area = f->display.mapRect(selected.index >= 0 ? selected.box : marked.box);
        double delta = pt.y() - track.first().y();
        anchors = {area.top() + delta, area.center().y() + delta, area.bottom() + delta};
        if (selected.kind == FPDF_PAGEOBJ_TEXT)
            anchors << f->display.map(QPointF(selected.m.e, selected.m.f)).y() + delta;
        if (marked.type == FPDF_ANNOT_FREETEXT)
            anchors << f->display.map(marked.anchor).y() + delta;
    }
    double best = 5. / zoom, adjust = 0;
    for (auto line : guides.value(i))
        for (double anchor : anchors)
            if (qAbs(line - anchor) < best) {
                best = qAbs(line - anchor);
                adjust = line - anchor;
            }
    return pt + QPointF(0, adjust);
}
void View::drawGuides(QPainter& painter, int i) const {
    if (!ruler || ruler->isHidden())
        return;
    painter.save();
    painter.setPen(QPen(QColor("#0b99c3"), 1. / zoom, Qt::DashLine));
    auto line = [&](double y) { painter.drawLine(QPointF(0, y), QPointF(layoutPages[i].width() / zoom, y)); };
    for (auto y : guides.value(i))
        line(y);
    if (guideCursor.y() >= 0 && hitPage(guideCursor) == i)
        line(local(guideCursor, i).y());
    painter.restore();
}
} // namespace studio
