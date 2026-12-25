import QtQuick

// Short message at the bottom of the window that slides up and goes away by itself.
Rectangle {
    id: root
    property bool shown: false

    function show(message, long) {
        label.text = message
        hideTimer.interval = long ? 8000 : 4500
        shown = true
        hideTimer.restart()
    }

    anchors.horizontalCenter: parent.horizontalCenter
    y: parent.height - (shown ? height + (Input.device === "gamepad" ? 82 : 24) * Theme.zoom : -8) // above the button hints
    scale: Theme.zoom
    transformOrigin: Item.Bottom
    width: Math.min(label.implicitWidth + 40, parent.width / Theme.zoom - 48)
    height: Math.max(48, label.implicitHeight + 24)
    radius: Theme.radiusMedium
    color: Theme.text
    opacity: shown ? 1 : 0
    visible: opacity > 0
    z: 1000
    Behavior on y { NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springDefault } }
    Behavior on opacity { NumberAnimation { duration: Theme.medium } }

    Timer { id: hideTimer; interval: 4500; onTriggered: root.shown = false }

    Text {
        id: label
        anchors.centerIn: parent
        width: Math.min(implicitWidth, root.parent.width / Theme.zoom - 88)
        wrapMode: Text.WordWrap
        color: Theme.bg
        font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium }
    }
    MouseArea { anchors.fill: parent; onClicked: root.shown = false }
}
