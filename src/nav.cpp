#include "nav.h"

#include <QPropertyAnimation>
#include <QQuickWindow>
#include <QVariant>

#include <algorithm>
#include <cmath>
#include <limits>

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
        // Left and right stay on their row unless there's really nothing on it
        const double score = std::max(0.0, ahead) + gap * (horizontal ? 6 : 2.5) + off * 0.15;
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
    for (QQuickItem *p = item->parentItem(); p; p = p->parentItem()) {
        if (!p->inherits("QQuickFlickable"))
            continue;
        const double y = p->property("contentY").toDouble();
        const double contentHeight = p->property("contentHeight").toDouble();
        const QRectF r = item->mapRectToItem(p, QRectF(0, 0, item->width(), item->height()));
        const double room = 32, below = 88; // the button hints sit at the bottom
        double to = y;
        if (r.top() < room)
            to = y + r.top() - room;
        else if (r.bottom() > p->height() - below)
            to = y + r.bottom() - p->height() + below;
        to = std::clamp(to, 0.0, std::max(0.0, contentHeight - p->height()));
        if (std::abs(to - y) > 0.5) {
            auto *a = new QPropertyAnimation(p, "contentY", p);
            a->setDuration(140);
            a->setEasingCurve(QEasingCurve::OutCubic);
            a->setEndValue(to);
            a->start(QAbstractAnimation::DeleteWhenStopped);
        }
        break;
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
