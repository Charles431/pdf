#pragma once
#include "jobs.h"
#include <QAbstractScrollArea>
#include <QCache>
#include <QSet>
#include <QPainterPath>
#include <QLockFile>
#include <functional>
namespace studio {
enum class Mode { Continuous, Single, Facing };
enum class Tool {
    Read,
    Edit,
    Text,
    Picture,
    Signature,
    Watermark,
    Pick,
    Note,
    FreeText,
    Highlight,
    Underline,
    Strike,
    Rectangle,
    Ellipse,
    Arrow,
    Ink
};
// Map local bookmarks in either direction when traversing page history.
struct PageTransition {
    int at = 0;
    int delta = 0;
    int moveTo = -1;
    QSet<int> removed;
    void apply(QSet<int>& marks, bool forward);
};
struct Revision {
    Source src;
    Info info;
    int page = 0;
    quint64 id = 0;
    PageTransition pages;
};
class View : public QAbstractScrollArea {
  public:
    explicit View(QWidget* parent = nullptr);
    ~View() override { cancelled->store(true); }
    QString path, recovery;
    std::unique_ptr<QLockFile> lock;
    QByteArray diskHash;
    QList<Revision> history;
    int cursor = -1;
    quint64 saved = 0, serial = 0;
    int pageRequests = 0, emptyPaints = 0;
    bool busy = false;
    bool dirty() const { return cursor >= 0 && history[cursor].id != saved; }
    Revision& rev() { return history[cursor]; }
    int count() const { return cursor < 0 ? 0 : history[cursor].info.sizes.size(); }
    int page = 0, fit = 1;
    double zoom = 1;
    Mode mode = Mode::Continuous;
    Tool tool = Tool::Read;
    int selectionPage = -1;
    Object selected;
    Mark marked;
    QString selection;
    QList<Hit> hits;
    int activeHit = -1, searchSerial = 0;
    QSet<int> bookmarks;
    QList<QRectF> layoutPages;
    std::function<void()> positionChanged;
    std::function<bool()> beforeSelection;
    std::function<void(const QString&)> notify;
    std::function<void(Tool, int, const QPolygonF&)> gesture;
    void zoomAt(double factor, QPointF localPosition);
    std::function<void()> pastePicture;
    void showRevision(int pos, int go, bool reset = true);
    void reflow(bool anchor = true);
    void navigate(int index, double y = 0);
    void clearSelection();
    void setTool(Tool t);
    Frame* visibleFrame(int i) const { return frames.object(i); }
    void trim(bool retain = true);
    void stopInteraction();
    Interaction layer;
    bool moving = false;
    bool replacing = false;
    QPointF dragDelta;
    int patches = 0;
    QPointF clickPoint;
    QPainterPath draftInk;
    QColor draftColor;
    std::function<void()> layoutChanged;
    void paintInteraction(QPainter& painter) const;
    friend class HorizontalRuler;
    QWidget* ruler = nullptr;
    QHash<int, QList<double>> guides;
    double pointerX = -1;
    QPointF guideCursor{-1, -1};
    void setRuler(bool show);
    void syncRuler();
    QList<QRectF> rulerSpans() const;
    QPointF snap(QPointF pt, int page, Qt::KeyboardModifiers mods, bool movingObject = false) const;
    void drawGuides(QPainter& painter, int page) const;

  protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void scrollContentsBy(int, int) override;
    void keyPressEvent(QKeyEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;

  private:
    QCache<int, Frame> frames{80 * 1024};
    QCache<int, QImage> prior{80 * 1024};
    int interactionId = 0;
    QSet<int> pending, failed;
    int epoch = 0;
    std::shared_ptr<std::atomic_bool> cancelled = std::make_shared<std::atomic_bool>(false);
    bool arranging = false, dragging = false, panning = false;
    QPointF last;
    QPolygonF track;
    QList<QRectF> highlights;
    QPointF offset() const;
    QPointF local(QPointF pos, int i) const;
    int hitPage(QPointF pos) const;
    void request(int i);
    void selectTo(QPointF point);
};
} // namespace studio
