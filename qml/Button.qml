import QtQuick

// Text button: "filled", "tonal", "danger" (filled red) or "text".
// Pressing squeezes it and squares the corners.
Item {
    id: root
    property string text
    property string icon
    property string kind: "tonal"
    property bool navigable: true
    activeFocusOnTab: true
    // Fill colour for "filled" and "danger"
    property color accent: kind === "danger" ? Theme.red : Theme.blue
    // Bigger, for the one main action of a page
    property bool large: false
    signal clicked()

    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) root.clicked() }
    Keys.onEnterPressed: root.clicked()
    Keys.onSpacePressed: event => { if (!event.isAutoRepeat) root.clicked() }

    implicitWidth: content.implicitWidth + (kind === "text" ? 24 : large ? 56 : 36)
    implicitHeight: large ? 56 : 40
    opacity: enabled ? 1 : 0.38

    readonly property color fill: kind === "filled" || kind === "danger" ? accent
                                : kind === "tonal" ? Theme.secondaryContainer : "transparent"
    readonly property color ink: kind === "filled" || kind === "danger" ? Theme.primaryText
                               : kind === "tonal" ? Theme.secondaryContainerText : Theme.blue

    Rectangle {
        anchors.centerIn: parent
        width: parent.width * (mouse.pressed ? 0.95 : 1)
        height: parent.height * (mouse.pressed ? 0.92 : 1)
        radius: mouse.pressed ? Theme.radiusSmall + 2 : height / 2
        color: root.fill
        FocusRing { target: root }
        Behavior on radius { NumberAnimation { duration: Theme.medium; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springFast } }
        Behavior on width { NumberAnimation { duration: Theme.medium; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springFast } }
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: root.ink
            opacity: mouse.pressed ? 0.14 : mouse.containsMouse ? 0.08 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.fast } }
        }
    }
    Row {
        id: content
        anchors.centerIn: parent
        spacing: 8
        Icon { anchors.verticalCenter: parent.verticalCenter; visible: root.icon !== ""; path: root.icon; size: root.large ? 26 : 18; color: root.ink }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: root.text
            color: root.ink
            font { family: Theme.font; pixelSize: root.large ? Theme.textTitle + 2 : Theme.textBody; weight: Font.Medium }
        }
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: Input.device === "mouse"
        cursorShape: root.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: if (root.enabled) root.clicked()
    }
}
