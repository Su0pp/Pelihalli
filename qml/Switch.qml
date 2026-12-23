import QtQuick

// M3 Expressive switch: the handle grows when on (with a check inside) and stretches
// while pressed; the track fills with the accent.
Item {
    id: root
    property bool checked: false
    property bool navigable: true
    activeFocusOnTab: true
    signal toggled()

    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) root.toggled() }
    Keys.onEnterPressed: root.toggled()
    Keys.onSpacePressed: event => { if (!event.isAutoRepeat) root.toggled() }

    implicitWidth: 52
    implicitHeight: 32
    opacity: enabled ? 1 : 0.38

    Rectangle {
        id: track
        anchors.fill: parent
        radius: height / 2
        color: root.checked ? Theme.blue : Theme.surfaceHighest
        border.width: root.checked ? 0 : 2
        border.color: Theme.outline
        FocusRing { target: root }
        Behavior on color { ColorAnimation { duration: Theme.medium } }
    }

    Rectangle {
        id: handle
        readonly property real size: ma.pressed ? 28 : root.checked ? 24 : 16
        width: ma.pressed ? size + 4 : size
        height: size
        radius: height / 2
        anchors.verticalCenter: parent.verticalCenter
        x: root.checked ? root.width - width - (root.height - height) / 2 : (root.height - height) / 2
        color: root.checked ? Theme.primaryText : Theme.textMuted
        Behavior on x { NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springFast } }
        Behavior on width { NumberAnimation { duration: Theme.medium; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springFast } }
        Behavior on height { NumberAnimation { duration: Theme.medium; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springFast } }
        Behavior on color { ColorAnimation { duration: Theme.medium } }

        Icon {
            anchors.centerIn: parent
            visible: root.checked
            path: Icons.check
            size: 16
            color: Theme.blue
        }
        // Hover/press halo
        Rectangle {
            anchors.centerIn: parent
            width: 40; height: 40; radius: 20
            z: -1
            color: root.checked ? Theme.blue : Theme.text
            opacity: ma.pressed ? 0.16 : ma.containsMouse ? 0.08 : 0
        }
    }

    MouseArea {
        id: ma
        anchors.fill: parent
        hoverEnabled: Input.device === "mouse"
        cursorShape: root.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: if (root.enabled) root.toggled()
    }
}
