import QtQuick

// How many of a game's achievements there are.
Rectangle {
    id: root
    property int done: 0
    property int total: 1
    readonly property bool all: done === total
    implicitHeight: 8
    radius: height / 2
    color: Theme.surfaceHighest
    Rectangle {
        visible: root.done > 0
        width: Math.max(height, parent.width * root.done / Math.max(1, root.total))
        height: parent.height
        radius: height / 2
        color: root.all ? Theme.green : Theme.yellow
        Behavior on width { NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springDefault } }
    }
}
