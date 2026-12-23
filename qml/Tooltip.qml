import QtQuick

// Small label that appears above its parent after a short hover.
Item {
    id: root
    property string text
    property bool shown: false

    anchors.horizontalCenter: parent.horizontalCenter
    anchors.bottom: parent.top
    anchors.bottomMargin: 10
    width: bubble.width
    height: bubble.height
    z: 100

    property bool open: false
    Timer {
        interval: 500
        running: root.shown
        onTriggered: root.open = true
    }
    onShownChanged: if (!shown) open = false

    Rectangle {
        id: bubble
        width: label.implicitWidth + 20
        height: label.implicitHeight + 10
        radius: Theme.radiusSmall
        color: Theme.surfaceHighest
        border.color: Theme.outline
        border.width: 1
        visible: opacity > 0
        opacity: root.open ? 1 : 0
        scale: root.open ? 1 : 0.85
        transformOrigin: Item.Bottom
        Behavior on opacity { NumberAnimation { duration: Theme.fast } }
        Behavior on scale { NumberAnimation { duration: Theme.medium; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springFast } }

        Text {
            id: label
            anchors.centerIn: parent
            text: root.text
            color: Theme.text
            font.family: Theme.font
            font.pixelSize: Theme.textSmall
        }
    }
}
