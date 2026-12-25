import QtQuick

// Round icon button. Pressing squeezes the corners (M3 Expressive shape morph);
// a checked button sits on a filled container with squarer corners.
Item {
    id: root
    property string icon
    property bool checked: false
    property bool navigable: true
    activeFocusOnTab: true
    property real size: 40
    property real iconSize: 22
    property string tip: ""
    property color container: Theme.surfaceHigh
    property color ink: checked ? Theme.primaryContainerText : Theme.text
    signal clicked()

    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) root.clicked() }
    Keys.onEnterPressed: root.clicked()
    Keys.onSpacePressed: event => { if (!event.isAutoRepeat) root.clicked() }

    implicitWidth: size
    implicitHeight: size
    opacity: enabled ? 1 : 0.38

    readonly property bool hovered: mouse.containsMouse && enabled
    readonly property bool pressed: mouse.pressed && enabled

    Rectangle {
        anchors.centerIn: parent
        width: root.size * (root.pressed ? 0.92 : 1)
        height: width
        radius: root.pressed ? Theme.radiusMedium
              : root.checked ? Theme.radiusLarge
              : width / 2
        color: root.checked ? Theme.primaryContainer : root.container

        FocusRing { target: root }
        Behavior on radius { NumberAnimation { duration: Theme.medium; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springFast } }
        Behavior on width { NumberAnimation { duration: Theme.medium; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springFast } }
        Behavior on color { ColorAnimation { duration: Theme.fast } }

        // State layer
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: root.checked ? Theme.primaryContainerText : Theme.text
            opacity: root.pressed ? 0.14 : root.hovered ? 0.08 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.fast } }
        }
    }

    Icon {
        anchors.centerIn: parent
        path: root.icon
        size: root.iconSize
        color: root.ink
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: Input.device === "mouse"
        cursorShape: root.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: if (root.enabled) root.clicked()
    }

    Tooltip {
        text: root.tip
        shown: root.tip !== "" && (root.hovered && !root.pressed || root.activeFocus && Input.device !== "mouse")
    }
}
