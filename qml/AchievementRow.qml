import QtQuick

// One achievement: its picture, what it's for, and when it was earned. What a hidden one is
// about only shows once it's chosen.
Rectangle {
    id: root
    property var entry
    property bool current: false
    property bool revealed: false
    readonly property bool secret: !!entry.hidden && !revealed
    signal chosen()

    implicitHeight: 76
    radius: Theme.radiusLarge
    color: current && Input.device !== "mouse" ? Theme.primaryContainer : Theme.surfaceHighest

    NetImage {
        id: picture
        anchors { left: parent.left; leftMargin: 12; verticalCenter: parent.verticalCenter }
        width: 52; height: 52
        radius: 12
        visible: !root.secret
        opacity: root.entry.faded ? 0.35 : 1
        source: root.secret ? "" : Theme.picture(root.entry.icon)
    }
    Rectangle {
        anchors.fill: picture
        visible: root.secret
        radius: 12
        color: Theme.surface
        Icon { anchors.centerIn: parent; path: Icons.lock; size: 24; color: Theme.textMuted }
    }
    Column {
        anchors { left: picture.right; leftMargin: 14; right: side.left; rightMargin: 14; verticalCenter: parent.verticalCenter }
        spacing: 2
        Text {
            width: parent.width
            text: root.secret ? qsTr("Hidden achievement") : root.entry.name
            color: root.entry.done ? Theme.text : Theme.textDim
            elide: Text.ElideRight
            font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium }
        }
        Text {
            width: parent.width
            text: root.secret ? qsTr("Choose it to see what it is") : root.entry.text
            color: root.current && Input.device !== "mouse" ? Theme.textDim : Theme.textMuted
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            font { family: Theme.font; pixelSize: Theme.textSmall }
        }
    }
    Column {
        id: side
        anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
        spacing: 2
        Text {
            anchors.right: parent.right
            visible: text !== ""
            text: root.entry.done ? (root.entry.when ? Theme.moment(root.entry.when) : qsTr("Earned")) : root.entry.worth
            color: root.entry.done ? Theme.green : Theme.textMuted
            font { family: Theme.font; pixelSize: Theme.textSmall; weight: Font.Medium }
        }
        Text {
            anchors.right: parent.right
            visible: text !== ""
            text: Theme.rarity(root.entry.rarity)
            color: Theme.textMuted
            font { family: Theme.font; pixelSize: Theme.textSmall }
        }
    }
    MouseArea { anchors.fill: parent; cursorShape: root.entry.hidden ? Qt.PointingHandCursor : Qt.ArrowCursor; onClicked: root.chosen() }
}
