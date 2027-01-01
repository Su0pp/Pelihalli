#include "nav.h"

#include <QKeyEvent>
#include <QPropertyAnimation>
#include <QQuickWindow>
#include <QVariant>

#include <algorithm>
#include <cmath>
#include <limits>

using namespace Qt::StringLiterals;

Nav::Nav(QObject *parent) : QObject(parent)
{
    // Between a dialog closing and the next thing having the focus there's a moment without
    m_settle.setSingleShot(true);
    m_settle.setInterval(150);
    connect(&m_settle, &QTimer::timeout, this, [this] { if (astray()) recover(); });
}

int Nav::nearest(const QRectF &from, const QList<QRectF> &to, int key)
{
    const bool horizontal = key == Qt::Key_Left || key == Qt::Key_Right;
    const double sign = key == Qt::Key_Right || key == Qt::Key_Down ? 1 : -1;
    int best = -1;
    double bestScore = std::numeric_limits<double>::max();
    for (int i = 0; i < to.size(); ++i) {
        const QRectF &r = to.at(i);
        // Along the direction of travel, and across it
        const double c0 = horizontal ? from.center().x() : from.center().y();
        const double c1 = horizontal ? r.center().x() : r.center().y();
        const double edge0 = sign > 0 ? (horizontal ? from.right() : from.bottom()) : (horizontal ? from.left() : from.top());
        const double edge1 = sign > 0 ? (horizontal ? r.left() : r.top()) : (horizontal ? r.right() : r.bottom());
        const double ahead = (edge1 - edge0) * sign;
        // Past the edge, give or take a few pixels of overlap
        if (ahead < -8 || (c1 - c0) * sign <= 1)
            continue;
        const double a0 = horizontal ? from.top() : from.left(), a1 = horizontal ? from.bottom() : from.right();
        const double b0 = horizontal ? r.top() : r.left(), b1 = horizontal ? r.bottom() : r.right();
        const double gap = std::max({ 0.0, b0 - a1, a0 - b1 });
        const double off = std::abs((b0 + b1) / 2 - (a0 + a1) / 2);
        // How far off the middle settles it within a row, but never skips one: under a wide field
        // everything is off the middle.
        // Left and right stay on their row unless there's really nothing on it
        const double score = std::max(0.0, ahead) + gap * (horizontal ? 6 : 2.5) + std::min(off * 0.15, 10 + off * 0.01);
        if (score < bestScore) {
            bestScore = score;
            best = i;
        }
    }
    return best;
}

QRectF Nav::rectOf(const QQuickItem *item)
{
    if (const auto *inner = item->property("navItem").value<QQuickItem *>())
        item = inner;
    return item->mapRectToScene(QRectF(0, 0, item->width(), item->height()));
}

void Nav::collect(QQuickItem *item, QList<QQuickItem *> &out)
{
    if (!item->isVisible() || !item->isEnabled())
        return;
    if (item->property("navigable").toBool() && item->width() > 0 && item->height() > 0) {
        out << item;
        return;
    }
    for (QQuickItem *c : item->childItems())
        collect(c, out);
}

void Nav::focus(QQuickItem *item, int key)
{
    const bool back = key == Qt::Key_Up || key == Qt::Key_Left;
    item->forceActiveFocus(back ? Qt::BacktabFocusReason : Qt::TabFocusReason);

    // Scroll whatever it sits in until it's in view, with some room around it
    auto glide = [](QQuickItem *view, const char *property, double from, double to, double most) {
        to = std::clamp(to, 0.0, std::max(0.0, most));
        if (std::abs(to - from) <= 0.5)
            return;
        auto *a = new QPropertyAnimation(view, property, view);
        a->setDuration(140);
        a->setEasingCurve(QEasingCurve::OutCubic);
        a->setEndValue(to);
        a->start(QAbstractAnimation::DeleteWhenStopped);
    };
    for (QQuickItem *p = item->parentItem(); p; p = p->parentItem()) {
        if (!p->inherits("QQuickFlickable"))
            continue;
        const QRectF r = item->mapRectToItem(p, QRectF(0, 0, item->width(), item->height()));
        const double room = 32, below = 88; // the button hints sit at the bottom
        const double y = p->property("contentY").toDouble(), tall = p->property("contentHeight").toDouble() - p->height();
        if (tall > 0) {
            const double to = item->property("atTop").toBool() ? 0
                            : r.top() < room ? y + r.top() - room
                            : r.bottom() > p->height() - below ? y + r.bottom() - p->height() + below : y;
            glide(p, "contentY", y, to, tall);
        }
        const double x = p->property("contentX").toDouble(), wide = p->property("contentWidth").toDouble() - p->width();
        if (wide > 0) {
            const double to = r.left() < room ? x + r.left() - room : r.right() > p->width() - room ? x + r.right() - p->width() + room : x;
            glide(p, "contentX", x, to, wide);
        }
    }
}

bool Nav::move(QQuickItem *scope, int key)
{
    if (!scope || !scope->window() || key < Qt::Key_Left || key > Qt::Key_Down)
        return false;
    QQuickItem *current = scope->window()->activeFocusItem();
    while (current && current != scope && !current->property("navigable").toBool())
        current = current->parentItem();
    if (!current || current == scope)
        return first(scope);

    QList<QQuickItem *> items;
    collect(scope, items);
    items.removeOne(current);
    QList<QRectF> rects;
    for (const QQuickItem *i : std::as_const(items))
        rects << rectOf(i);
    const int i = nearest(rectOf(current), rects, key);
    if (i < 0)
        return false;
    focus(items.at(i), key);
    return true;
}

QStringList Nav::cutOff(QQuickItem *scope, QQuickItem *start, int *reached)
{
    QList<QQuickItem *> items;
    collect(scope, items);
    QList<QRectF> rects;
    for (const QQuickItem *i : std::as_const(items))
        rects << rectOf(i);
    QSet<qsizetype> seen;
    QList<qsizetype> next;
    while (start && !items.contains(start))
        start = start->parentItem();
    if (start)
        next << items.indexOf(start);
    while (!next.isEmpty()) {
        const qsizetype at = next.takeLast();
        if (seen.contains(at))
            continue;
        seen << at;
        QList<QRectF> others = rects;
        others.removeAt(at);
        for (int key = Qt::Key_Left; key <= Qt::Key_Down; ++key)
            if (const int to = nearest(rects.at(at), others, key); to >= 0)
                next << (to >= at ? to + 1 : to);
    }
    *reached = int(seen.size());
    QStringList out;
    for (qsizetype i = 0; i < items.size(); ++i)
        if (!seen.contains(i)) {
            const QRectF &r = rects.at(i);
            out << u"%1 \"%2\" at %3,%4 %5×%6"_s.arg(QString::fromLatin1(items.at(i)->metaObject()->className()).section(u'_', 0, 0), items.at(i)->property("text").toString())
                       .arg(r.x(), 0, 'f', 0).arg(r.y(), 0, 'f', 0).arg(r.width(), 0, 'f', 0).arg(r.height(), 0, 'f', 0);
        }
    return out;
}

bool Nav::first(QQuickItem *scope)
{
    if (!scope)
        return false;
    QList<QQuickItem *> items;
    collect(scope, items);
    if (items.isEmpty())
        return false;
    QQuickItem *best = items.first();
    for (QQuickItem *i : std::as_const(items)) {
        const QRectF a = rectOf(i), b = rectOf(best);
        if (a.top() < b.top() - 8 || (std::abs(a.top() - b.top()) <= 8 && a.left() < b.left()))
            best = i;
    }
    focus(best, 0);
    return true;
}

bool Nav::closest(QQuickItem *scope) { return closest(scope, m_last); }

bool Nav::closest(QQuickItem *scope, const QRectF &from)
{
    if (from.isNull())
        return first(scope);
    QList<QQuickItem *> items;
    if (scope)
        collect(scope, items);
    QQuickItem *best = nullptr;
    double least = std::numeric_limits<double>::max();
    for (QQuickItem *i : std::as_const(items)) {
        // The same row first: the next one moved up to where the deleted one was
        const QPointF d = rectOf(i).center() - from.center();
        const double score = std::abs(d.x()) + 4 * std::abs(d.y());
        if (score < least) {
            least = score;
            best = i;
        }
    }
    if (best)
        focus(best, 0);
    return best;
}

void Nav::watch(QQuickWindow *window)
{
    if (m_window == window)
        return;
    if (m_window) {
        m_window->removeEventFilter(this);
        disconnect(m_window, nullptr, this, nullptr);
    }
    m_window = window;
    if (!window)
        return;
    window->installEventFilter(this);
    connect(window, &QQuickWindow::activeFocusItemChanged, this, [this] {
        disconnect(m_seen);
        if (const QQuickItem *item = m_window->activeFocusItem())
            m_seen = connect(item, &QQuickItem::visibleChanged, this, [this] { if (astray()) m_settle.start(); });
        if (astray())
            m_settle.start();
        else
            note();
    });
}

QQuickItem *Nav::popupOf(QQuickItem *item)
{
    for (; item; item = item->parentItem())
        if (item->inherits("QQuickPopupItem"))
            return item;
    return nullptr;
}

bool Nav::astray() const
{
    if (!m_window || !m_window->isActive())
        return false; // nothing has it while another window does
    const QQuickItem *item = m_window->activeFocusItem();
    return !item || item == m_window->contentItem() || !item->isVisible();
}

void Nav::note()
{
    QQuickItem *item = m_window ? m_window->activeFocusItem() : nullptr;
    while (item && !item->property("navigable").toBool())
        item = item->parentItem();
    if (!item)
        return;
    m_popup = popupOf(item);
    (m_popup ? m_lastInner : m_last) = rectOf(item);
}

void Nav::recover()
{
    QList<QQuickItem *> all = m_window->contentItem()->childItems();
    for (QQuickItem *layer : std::as_const(all)) {
        if (!layer->inherits("QQuickOverlay") || !layer->isVisible())
            continue;
        QList<QQuickItem *> popups = layer->childItems();
        std::stable_sort(popups.begin(), popups.end(), [](const QQuickItem *a, const QQuickItem *b) { return a->z() > b->z(); });
        for (QQuickItem *p : std::as_const(popups))
            if (p->inherits("QQuickPopupItem") && p->isVisible() && (p == m_popup ? closest(p, m_lastInner) : first(p)))
                return;
    }
    emit lost();
}

bool Nav::eventFilter(QObject *object, QEvent *event)
{
    if (object != m_window || event->type() != QEvent::KeyPress)
        return false;
    if (!astray()) {
        note(); // the page may have scrolled since it got the focus
        return false;
    }
    recover();
    // Moving or choosing starts from what's just been given the focus, once that can be seen
    const int key = static_cast<QKeyEvent *>(event)->key();
    return !astray() && ((key >= Qt::Key_Left && key <= Qt::Key_Down) || key == Qt::Key_Return || key == Qt::Key_Enter);
}
