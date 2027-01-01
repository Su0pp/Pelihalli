#pragma once

#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRectF>
#include <QTimer>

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
    explicit Nav(QObject *parent = nullptr);

    // Handles an arrow key inside `scope`. False when there's nothing that way.
    Q_INVOKABLE bool move(QQuickItem *scope, int key);
    // Focuses the first item of `scope` in reading order.
    Q_INVOKABLE bool first(QQuickItem *scope);

    // Focuses the item of `scope` closest to where the focus last was.
    Q_INVOKABLE bool closest(QQuickItem *scope);
    // Watches a window for the focus getting lost, which leaves a controller with nothing to press:
    // what had it was deleted, or is in a dialog that's gone. An open popup gets it back by itself,
    // for anything else there's lost().
    Q_INVOKABLE void watch(QQuickWindow *window);

    // The best of `to` from `from` in the direction of `key`, or -1.
    static int nearest(const QRectF &from, const QList<QRectF> &to, int key);
    // For development: what of `scope` can't be reached from `start` with the arrow keys, and how many can.
    static QStringList cutOff(QQuickItem *scope, QQuickItem *start, int *reached);

signals:
    void lost();

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    bool astray() const;
    void note();
    void recover();
    static QQuickItem *popupOf(QQuickItem *item);
    QPointer<QQuickWindow> m_window;
    QTimer m_settle;
    QMetaObject::Connection m_seen; // whether what has the focus still can be
    QRectF m_last;      // where the focus was, outside of popups
    QRectF m_lastInner; // and in the popup it was in last
    QPointer<QQuickItem> m_popup;
    bool closest(QQuickItem *scope, const QRectF &from);
    static void collect(QQuickItem *item, QList<QQuickItem *> &out);
    static QRectF rectOf(const QQuickItem *item);
    static void focus(QQuickItem *item, int key);
};
