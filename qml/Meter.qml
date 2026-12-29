import QtQuick

// One line of how busy something is, with a bar
Item {
    id: root
    property string name
    property string value
    property string more
    property real level: 0 // 0–1
    property color tint: Theme.blue
    width: 300
    height: 44
    Text { id: label; text: root.name; color: Theme.textDim; font { family: Theme.font; pixelSize: 15 } }
    Row {
        anchors.right: parent.right
        spacing: 10
        Text { visible: text !== ""; text: root.more; color: Theme.textMuted; font { family: Theme.font; pixelSize: 15; features: ({ "tnum": 1 }) } }
        Text { text: root.value; color: Theme.text; font { family: Theme.font; pixelSize: 15; weight: Font.Medium; features: ({ "tnum": 1 }) } }
    }
    Rectangle {
        y: 27
        width: parent.width; height: 6
        radius: 3
        color: Theme.tint(Theme.text, 0.12)
        Rectangle {
            height: 6
            radius: 3
            width: Math.max(6, parent.width * Math.max(0, Math.min(1, root.level)))
            color: root.tint
            Behavior on width { NumberAnimation { duration: 500; easing.type: Easing.OutCubic } }
        }
    }
}
