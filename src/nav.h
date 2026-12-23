#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QQuickItem>
#include <QRectF>

// Moves the focus with the arrow keys, for keyboard and controller alike.
//
// Anything with `property bool navigable: true` can be landed on. A page or popup hands the
// arrow keys its own controls don't use to move(), which looks for the nearest such item in
// that direction. Nothing has to be wired up by hand, so new controls are reachable from
// the start. An item with a `navItem` property is measured by that item instead: the games
// grid uses it to stand in for its current card. One with `property bool atTop: true` brings the
// page back to its top.
class Nav : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    using QObject::QObject;

    // Handles an arrow key inside `scope`. False when there's nothing that way.
    Q_INVOKABLE bool move(QQuickItem *scope, int key);
    // Focuses the first item of `scope` in reading order.
    Q_INVOKABLE bool first(QQuickItem *scope);

    // The best of `to` from `from` in the direction of `key`, or -1.
    static int nearest(const QRectF &from, const QList<QRectF> &to, int key);

private:
    static void collect(QQuickItem *item, QList<QQuickItem *> &out);
    static QRectF rectOf(const QQuickItem *item);
    static void focus(QQuickItem *item, int key);
};
