import QtQuick

// The cover of a game that has none: its store's sign in a big shape, and its name.
Item {
    id: root
    property string name
    property string sign
    property real size: 16
    property int lines: 4
    readonly property color accent: Theme.nameColor(name)
    ExpressiveShape {
        anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: parent.height * 0.17 }
        width: parent.width * 0.5
        height: width
        color: Theme.tint(root.accent, 0.2)
        lobesA: 6 + root.name.length % 5
        depthA: 0.09
        Icon { anchors.centerIn: parent; path: root.sign; size: parent.width * 0.5; color: root.accent }
    }
    Text {
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: root.lines > 3 ? 14 : 12; bottomMargin: root.lines > 3 ? 20 : 18 }
        horizontalAlignment: Text.AlignHCenter
        text: root.name
        color: Theme.text
        wrapMode: Text.Wrap
        maximumLineCount: root.lines
        elide: Text.ElideRight
        font { family: Theme.font; pixelSize: root.size; weight: Font.Medium }
    }
}
