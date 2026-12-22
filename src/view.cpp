#include "view.h"
#include <QPainter>
#include <QScrollBar>
#include <QMouseEvent>
#include <QApplication>
#include <cmath>
namespace studio {
void PageTransition::apply(QSet<int>& marks, bool forward) {
    if (delta == 0 && moveTo < 0)
        return;
    QSet<int> result;
    const auto shift = forward ? delta : -delta;
    const int from = forward ? at : moveTo, to = forward ? moveTo : at;
    if (shift < 0)
        removed.clear();
    for (int i : std::as_const(marks)) {
        if (moveTo >= 0) {
            if (i == from)
                i = to;
            else if (i > from && i <= to)
                --i;
            else if (i < from && i >= to)
                ++i;
        } else if (i >= at) {
            if (shift < 0 && i < at - shift) {
                removed.insert(i);
                continue;
            }
            i += shift;
        }
        result.insert(i);
    }
    if (shift > 0)
        result.unite(removed);
    marks = std::move(result);
}
View::View(QWidget* parent) : QAbstractScrollArea(parent) {
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::StrongFocus);
    viewport()->setMouseTracking(true);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    verticalScrollBar()->setSingleStep(54);
    horizontalScrollBar()->setSingleStep(54);
}
void View::paintInteraction(QPainter& painter) const {
    if ((!moving && !replacing) || layer.underlay.isNull())
        return;
    painter.drawImage(layer.area, layer.underlay);
    if (moving)
        painter.drawImage(layer.area.translated(dragDelta), layer.foreground);
}
void View::stopInteraction() {
    ++interactionId;
    moving = false;
    replacing = false;
    draftInk = {};
    dragDelta = {};
    layer = {};
    viewport()->update();
}
void View::trim(bool retain) {
    if (!retain)
        prior.clear();
    else
        for (int i : frames.keys()) {
            auto f = frames.object(i);
            if (!f || !layoutPages.value(i).intersects(QRectF(viewport()->rect()).translated(offset())))
                continue;
            auto image = f->pixels;
            if (i == selectionPage && moving) {
                auto size = layoutPages[i].size() / zoom;
                QPainter painter(&image);
                painter.scale(image.width() / size.width(), image.height() / size.height());
                paintInteraction(painter);
            }
            prior.insert(i, new QImage(image), image.sizeInBytes() / 1024 + 1);
        }
    if (!replacing)
        stopInteraction();
    cancelled->store(true);
    cancelled = std::make_shared<std::atomic_bool>(false);
    ++epoch;
    frames.clear();
    pending.clear();
    failed.clear();
}
void View::showRevision(int pos, int go, bool reset) {
    bool keep = cursor >= 0 && !reset && rev().info.sizes == history[pos].info.sizes;
    if (!keep)
        guides.clear();
    trim(keep);
    cursor = pos;
    page = qBound(0, go, count() - 1);
    clearSelection();
    hits.clear();
    ++searchSerial;
    activeHit = -1;
    auto y = verticalScrollBar()->value();
    reflow(false);
    if (reset)
        navigate(page);
    else
        verticalScrollBar()->setValue(y);
    viewport()->update();
}
void View::clearSelection() {
    stopInteraction();
    selected = {};
    marked = {};
    selection.clear();
    highlights.clear();
    selectionPage = -1;
    dragging = false;
    panning = false;
    track.clear();
    viewport()->update();
}
void View::setTool(Tool t) {
    clearSelection();
    tool = t;
    viewport()->setCursor(tool == Tool::Read                         ? Qt::IBeamCursor
                          : tool == Tool::Edit || tool == Tool::Pick ? Qt::ArrowCursor
                                                                     : Qt::CrossCursor);
}
QPointF View::offset() const {
    return {double(horizontalScrollBar()->value()), double(verticalScrollBar()->value())};
}
QPointF View::local(QPointF pos, int i) const {
    return (pos + offset() - layoutPages[i].topLeft()) / zoom;
}
int View::hitPage(QPointF pos) const {
    auto pt = pos + offset();
    for (int i = 0; i < layoutPages.size(); ++i)
        if (layoutPages[i].contains(pt))
            return i;
    return -1;
}
void View::reflow(bool anchor) {
    if (!count() || arranging)
        return;
    arranging = true;
    auto old = zoom;
    auto relative = layoutPages.value(page);
    auto delta = relative.isEmpty() ? 0 : qMax(0., offset().y() - relative.top()) / old;
    auto& sizes = rev().info.sizes;
    double w = viewport()->width(), h = viewport()->height();
    auto ref = sizes[page];
    bool pair = mode == Mode::Facing;
    if (pair) {
        int a = page / 2 * 2;
        ref.setWidth(sizes[a].width() + sizes.value(a + 1, sizes[a]).width());
        ref.setHeight(qMax(sizes[a].height(), sizes.value(a + 1).height()));
    }
    if (fit) {
        zoom = (w - 48 - (pair ? 16 : 0)) / ref.width();
        if (fit == 2)
            zoom = qMin(zoom, (h - 38) / ref.height());
        zoom = qBound(.05, zoom, 6.);
    }
    if (!qFuzzyCompare(old, zoom))
        trim();
    layoutPages.fill(QRectF(), count());
    double y = 18, maxWidth = w;
    int start = mode == Mode::Single ? page : 0;
    int end = mode == Mode::Single ? page + 1 : count();
    for (int i = start; i < end; i += pair ? 2 : 1) {
        auto a = sizes[i] * zoom;
        auto b = pair && i + 1 < end ? sizes[i + 1] * zoom : QSizeF(0, 0);
        double width = a.width() + (b.width() > 0 ? 16 + b.width() : 0);
        double x = qMax(18., (w - width) / 2);
        layoutPages[i] = QRectF({x, y}, a);
        if (b.width() > 0)
            layoutPages[i + 1] = QRectF({x + a.width() + 16, y}, b);
        y += qMax(a.height(), b.height()) + 18;
        maxWidth = qMax(maxWidth, width + 36);
    }
    horizontalScrollBar()->setRange(0, int(qMin(2.e9, qMax(0., maxWidth - w))));
    verticalScrollBar()->setRange(0, int(qMin(2.e9, qMax(0., y - h))));
    verticalScrollBar()->setPageStep(int(h * .92));
    horizontalScrollBar()->setPageStep(int(w * .9));
    if (anchor)
        verticalScrollBar()->setValue(int(layoutPages[page].top() - 18 + delta * zoom));
    arranging = false;
    syncRuler();
    if (layoutChanged)
        layoutChanged();
    viewport()->update();
    if (positionChanged)
        positionChanged();
}
void View::navigate(int i, double y) {
    if (i < 0 || i >= count())
        return;
    page = i;
    if (mode == Mode::Single || fit)
        reflow(false);
    arranging = true;
    verticalScrollBar()->setValue(
        qRound(layoutPages[i].top() + y * zoom - (y > 0 ? viewport()->height() * .25 : 18)));
    arranging = false;
    syncRuler();
    if (layoutChanged)
        layoutChanged();
    viewport()->update();
    if (positionChanged)
        positionChanged();
}
void View::scrollContentsBy(int, int) {
    syncRuler();
    viewport()->update();
    if (arranging || !count() || mode == Mode::Single)
        return;
    auto y = offset().y() + viewport()->height() * .34;
    auto it = std::lower_bound(layoutPages.cbegin(), layoutPages.cend(), y,
                               [](const QRectF& r, double y) { return r.top() < y; });
    int i = qMax(0, int(it - layoutPages.cbegin()) - 1);
    if (mode == Mode::Facing)
        i = i / 2 * 2;
    if (page != i) {
        page = i;
        if (positionChanged)
            positionChanged();
    }
}
void View::resizeEvent(QResizeEvent* e) {
    QAbstractScrollArea::resizeEvent(e);
    syncRuler();
    reflow();
}
void View::request(int i) {
    if (pending.contains(i) || failed.contains(i) || pending.size() >= 8)
        return;
    auto sz = layoutPages[i].size() * devicePixelRatioF();
    double factor = std::min(
        {1., std::sqrt(9500000. / (sz.width() * sz.height())), 12000. / qMax(sz.width(), sz.height())});
    auto pixels = (sz * factor).toSize().expandedTo({1, 1});
    pending.insert(i);
    ++pageRequests;
    job(
        this,
        [s = rev().src, i, pixels, cancel = cancelled]() {
            if (cancel->load())
                return Frame{};
            return frame(cached(s), i, pixels);
        },
        [this, i, stamp = epoch](Frame f, QString err) {
            if (epoch != stamp)
                return;
            pending.remove(i);
            prior.remove(i);
            if (!err.isEmpty()) {
                failed.insert(i);
                if (notify)
                    notify(err);
            } else {
                auto cost = (f.pixels.sizeInBytes() + f.glyphs.size() * sizeof(Glyph) +
                             f.items.size() * sizeof(Object)) /
                                1024 +
                            1;
                if (!frames.insert(i, new Frame(std::move(f)), cost))
                    failed.insert(i);
            }
            viewport()->update();
        },
        2);
}
void View::paintEvent(QPaintEvent*) {
    QPainter painter(viewport());
    auto dark = palette().color(QPalette::Window).lightness() < 120;
    painter.fillRect(viewport()->rect(), dark ? QColor("#151b23") : QColor("#e2e8ef"));
    if (!count()) {
        painter.drawText(viewport()->rect(), Qt::AlignCenter, tr2("正在打开文档…", "Opening document…"));
        return;
    }
    auto clip = QRectF(viewport()->rect()).translated(offset());
    painter.translate(-offset());
    int first = mode == Mode::Single
                    ? page
                    : qMax(0, int(std::lower_bound(layoutPages.cbegin(), layoutPages.cend(), clip.top(),
                                                   [](const QRectF& r, double y) { return r.top() < y; }) -
                                  layoutPages.cbegin()) -
                                  2);
    for (int i = first; i < count(); ++i) {
        const auto& rect = layoutPages[i];
        if (rect.top() > clip.bottom() || (mode == Mode::Single && i != page))
            break;
        if (!rect.intersects(clip))
            continue;
        painter.fillRect(rect.adjusted(-1, -1, 1, 2), QColor(10, 25, 40, 40));
        auto f = frames.object(i);
        if (!f) {
            if (auto snapshot = prior.object(i)) {
                painter.drawImage(rect, *snapshot);
                request(i);
                continue;
            }
            ++emptyPaints;
            painter.fillRect(rect, Qt::white);
            painter.setPen(QColor("#687587"));
            painter.drawText(rect, Qt::AlignCenter,
                             failed.contains(i) ? tr2("此页无法渲染", "Render failed")
                                                : QString::number(i + 1));
            request(i);
            continue;
        }
        painter.drawImage(rect, f->pixels);
        painter.save();
        painter.setClipRect(rect);
        painter.translate(rect.topLeft());
        painter.scale(zoom, zoom);
        painter.setRenderHint(QPainter::Antialiasing);
        if (i == selectionPage) {
            paintInteraction(painter);
            if (replacing && !draftInk.isEmpty())
                painter.fillPath(draftInk, draftColor);
        }
        for (int j = 0; j < hits.size(); ++j)
            if (hits[j].page == i)
                for (auto r : hits[j].rects)
                    painter.fillRect(r, j == activeHit ? QColor(255, 133, 16, 130) : QColor(255, 217, 0, 95));
        painter.setPen(QPen(QColor(15, 153, 153, 110), 1 / zoom, Qt::DotLine));
        if (tool == Tool::Edit)
            for (auto& o : f->items)
                if (o.kind == FPDF_PAGEOBJ_TEXT &&
                    !(replacing && i == selectionPage && o.index == selected.index))
                    painter.drawRect(f->display.mapRect(o.box));
        if (i == selectionPage) {
            for (auto r : highlights)
                painter.fillRect(r, QColor(61, 134, 255, 85));
            painter.setPen(QPen(QColor("#008b80"), 1.6 / zoom));
            if (!replacing && (selected.index >= 0 || marked.index >= 0)) {
                auto r = f->display.mapRect(selected.index >= 0 ? selected.box : marked.box);
                if (moving)
                    r.translate(dragDelta);
                painter.drawRect(r.adjusted(-2, -2, 2, 2));
            }
            if (dragging && !track.isEmpty() && tool >= Tool::Highlight) {
                auto box = QRectF(track.first(), track.last()).normalized();
                if (tool == Tool::Ink || tool == Tool::Arrow)
                    painter.drawPolyline(track);
                else if (tool == Tool::Ellipse)
                    painter.drawEllipse(box);
                else
                    painter.drawRect(box);
            }
        }
        drawGuides(painter, i);
        painter.restore();
    }
}
void View::keyPressEvent(QKeyEvent* e) {
    if (e->matches(QKeySequence::Paste) && pastePicture) {
        pastePicture();
        e->accept();
        return;
    }
    if (!busy && count() && (e->key() == Qt::Key_PageDown || e->key() == Qt::Key_PageUp)) {
        navigate(qBound(0, page + (e->key() == Qt::Key_PageDown ? 1 : -1), count() - 1));
        e->accept();
        return;
    }
    QAbstractScrollArea::keyPressEvent(e);
}
void View::zoomAt(double factor, QPointF pt) {
    if (!count() || busy || dragging || panning)
        return;
    int i = hitPage(pt);
    if (i < 0)
        i = page;
    auto anchor = local(pt, i);
    double next = qBound(.1, zoom * factor, 6.);
    if (qFuzzyCompare(next, zoom))
        return;
    fit = 0;
    trim();
    zoom = next;
    reflow(false);
    auto scroll = layoutPages[i].topLeft() + anchor * zoom - pt;
    horizontalScrollBar()->setValue(qRound(scroll.x()));
    verticalScrollBar()->setValue(qRound(scroll.y()));
    syncRuler();
    viewport()->update();
}
void View::wheelEvent(QWheelEvent* e) {
    double steps = e->angleDelta().y() / 120.;
    if (steps == 0)
        steps = e->pixelDelta().y() / 100.;
    if (steps != 0) {
        pointerX = e->position().x();
        zoomAt(std::pow(1.15, qBound(-4., steps, 4.)), e->position());
        e->accept();
    } else if (e->angleDelta().x() || e->pixelDelta().x())
        QAbstractScrollArea::wheelEvent(e);
    else
        e->accept();
}
void View::selectTo(QPointF point) {
    auto f = frames.object(selectionPage);
    if (!f || f->glyphs.empty() || track.isEmpty())
        return;
    auto closest = [&](QPointF v) {
        double best = 1e15;
        int found = -1;
        for (int i = 0; i < f->glyphs.size(); ++i) {
            auto& g = f->glyphs[i];
            if (g.rect.isEmpty() || !g.code)
                continue;
            auto dist = QLineF(v, g.rect.center()).length();
            if (dist < best) {
                best = dist;
                found = i;
            }
        }
        return found;
    };
    int a = closest(track.first()), b = closest(point);
    if (a < 0 || b < 0)
        return;
    if (a > b)
        std::swap(a, b);
    highlights.clear();
    selection.clear();
    for (int j = a; j <= b; ++j) {
        auto& g = f->glyphs[j];
        if (!g.code)
            continue;
        if (!g.rect.isEmpty())
            highlights.append(g.rect);
        selection += QString::fromUcs4(&g.code, 1);
    }
    viewport()->update();
}
void View::mousePressEvent(QMouseEvent* e) {
    if (busy || !count())
        return;
    auto pos = e->position();
    int i = hitPage(pos);
    if (e->button() == Qt::MiddleButton) {
        panning = true;
        last = pos;
        viewport()->setCursor(Qt::ClosedHandCursor);
        return;
    }
    if (e->button() != Qt::LeftButton || i < 0)
        return;
    if (beforeSelection && !beforeSelection())
        return;
    auto f = frames.object(i);
    if (!f)
        return;
    setFocus();
    clearSelection();
    selectionPage = page = i;
    clickPoint = pos;
    if (positionChanged)
        positionChanged();
    auto pt = snap(local(pos, i), i, e->modifiers());
    track.append(pt);
    dragging = true;
    auto containsPoint = [pt, f](QRectF box) {
        return f->display.mapRect(box).adjusted(-3, -3, 3, 3).contains(pt);
    };
    if (tool == Tool::Edit) {
        for (auto it = f->items.crbegin(); it != f->items.crend(); ++it)
            if (containsPoint(it->box)) {
                if (selected.index < 0 || it->kind == FPDF_PAGEOBJ_TEXT)
                    selected = *it;
                if (it->kind == FPDF_PAGEOBJ_TEXT)
                    break;
            }
    } else if (tool == Tool::Pick) {
        for (auto it = f->marks.crbegin(); it != f->marks.crend(); ++it)
            if (containsPoint(it->box)) {
                marked = *it;
                break;
            }
    }
    if (selected.index >= 0 || (marked.index >= 0 && marked.owned)) {
        bool note = marked.index >= 0;
        int index = note ? marked.index : selected.index;
        auto area = f->display.mapRect(note ? marked.box : selected.box);
        int seq = ++interactionId;
        job(
            this,
            [s = rev().src, i, pixels = f->pixels.size(), index, area, note] {
                return isolate(s, i, pixels, index, area, note);
            },
            [this, seq](Interaction cut, QString err) {
                if (seq != interactionId)
                    return;
                if (!err.isEmpty()) {
                    if (notify)
                        notify(err);
                    return;
                }
                layer = std::move(cut);
                ++patches;
                if (moving || replacing)
                    viewport()->update();
            },
            4);
    }
    viewport()->update();
}
void View::mouseMoveEvent(QMouseEvent* e) {
    pointerX = e->position().x();
    if (ruler && !ruler->isHidden())
        ruler->update();
    if (panning) {
        auto d = e->position() - last;
        last = e->position();
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - int(d.x()));
        verticalScrollBar()->setValue(verticalScrollBar()->value() - int(d.y()));
        return;
    }
    if (!dragging || selectionPage < 0)
        return;
    auto point = snap(local(e->position(), selectionPage), selectionPage, e->modifiers(), true);
    if (tool == Tool::Read) {
        selectTo(point);
        return;
    }
    auto old = track.last();
    if (tool != Tool::Ink && track.size() > 1)
        track.removeLast();
    if (track.size() < 40000)
        track.append(point);
    auto origin = layoutPages[selectionPage].topLeft() - offset();
    auto updateLocal = [&](QRectF r) {
        auto rect = QRectF(origin + r.topLeft() * zoom, r.size() * zoom);
        viewport()->update(rect.toAlignedRect().adjusted(-10, -10, 10, 10));
    };
    if ((tool == Tool::Edit && selected.index >= 0) || (tool == Tool::Pick && marked.owned)) {
        auto f = frames.object(selectionPage);
        if (!f)
            return;
        auto area = f->display.mapRect(tool == Tool::Edit ? selected.box : marked.box).adjusted(-6, -6, 6, 6);
        updateLocal(area.translated(dragDelta));
        dragDelta = point - track.first();
        moving = QLineF(point, track.first()).length() * zoom > 4;
        updateLocal(area.translated(dragDelta));
    } else if (tool == Tool::Ink)
        updateLocal(QRectF(old, point).normalized());
    else if (tool >= Tool::Highlight) {
        updateLocal(QRectF(track.first(), old).normalized());
        updateLocal(QRectF(track.first(), point).normalized());
    }
}
void View::mouseReleaseEvent(QMouseEvent* e) {
    if (panning) {
        panning = false;
        viewport()->unsetCursor();
        return;
    }
    if (!dragging || selectionPage < 0 || track.isEmpty())
        return;
    dragging = false;
    auto f = frames.object(selectionPage);
    if (!f)
        return;
    auto pt = snap(local(e->position(), selectionPage), selectionPage, e->modifiers(), true);
    if (tool == Tool::Read) {
        if (QLineF(pt, track.first()).length() * zoom > 2)
            selectTo(pt);
    } else {
        if (tool != Tool::Ink && track.size() > 1)
            track.removeLast();
        track.append(pt);
        if (moving) {
            dragDelta = pt - track.first();
            moving = QLineF(pt, track.first()).length() * zoom > 4;
        }
        auto points = f->display.inverted().map(track);
        if (gesture)
            gesture(tool, selectionPage, points);
    }
    viewport()->update();
}
} // namespace studio
