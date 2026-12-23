import QtQuick

// M3 Expressive slider: a thick rounded track split by a tall handle bar, which
// narrows while dragged. Whole steps between `from` and `to`.
Item {
    id: root
    property real from: 0
    property real to: 100
    property real value: 50
    property real stepSize: 1
    property color accent: Theme.blue
    signal moved(real value)
    property bool navigable: true
    activeFocusOnTab: true
    // Left and right change the value, so only up and down leave the slider
    Keys.onPressed: event => {
        const d = event.key === Qt.Key_Left ? -1 : event.key === Qt.Key_Right ? 1 : 0
        if (d === 0) return
        const v = Math.max(from, Math.min(to, value + d * stepSize))
        if (v !== value) moved(v)
        event.accepted = true
    }

    FocusRing { target: root; radius: 12 }

    implicitWidth: 240
    implicitHeight: 44

    readonly property real frac: (value - from) / Math.max(1e-9, to - from)
    readonly property real gap: 6
    readonly property real handleX: frac * (width - handle.width)

    Rectangle {
        anchors { verticalCenter: parent.verticalCenter; left: parent.left }
        width: Math.max(0, root.handleX - root.gap)
        height: 16
        radius: 8
        color: root.accent
    }
    Rectangle {
        anchors { verticalCenter: parent.verticalCenter; right: parent.right }
        width: Math.max(0, root.width - root.handleX - handle.width - root.gap)
        height: 16
        radius: 8
        color: Theme.surfaceHighest
    }
    Rectangle {
        id: handle
        x: root.handleX
        anchors.verticalCenter: parent.verticalCenter
        width: ma.pressed ? 2 : 4
        height: 44
        radius: 2
        color: root.accent
        Behavior on width { NumberAnimation { duration: Theme.fast } }
    }

    MouseArea {
        id: ma
        anchors.fill: parent
        hoverEnabled: Input.device === "mouse"
        cursorShape: Qt.PointingHandCursor
        preventStealing: true
        function set(mx) {
            const f = Math.max(0, Math.min(1, mx / root.width))
            const v = Math.round((root.from + f * (root.to - root.from)) / root.stepSize) * root.stepSize
            if (v !== root.value) root.moved(v)
        }
        onPressed: mouse => set(mouse.x)
        onPositionChanged: mouse => { if (pressed) set(mouse.x) }
        onWheel: wheel => root.moved(Math.max(root.from, Math.min(root.to, root.value + (wheel.angleDelta.y > 0 ? root.stepSize : -root.stepSize))))
    }
}
