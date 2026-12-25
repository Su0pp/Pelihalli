import QtQuick

// A game's achievements in short: how many there are, and the last ones.
Rectangle {
    id: awardsCard
    property var awards // Library.achievements.of()
    signal opened()
    property bool navigable: true
    activeFocusOnTab: true
    implicitHeight: 104
    radius: Theme.radiusXL
    color: area.containsMouse ? Theme.surfaceHigh : Theme.surface
    border { width: 1; color: Theme.outlineDim }
    FocusRing { target: awardsCard }
    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) awardsCard.opened() }
    Keys.onEnterPressed: awardsCard.opened()
    Keys.onSpacePressed: event => { if (!event.isAutoRepeat) awardsCard.opened() }
    ExpressiveShape {
        id: awardsMark
        anchors { left: parent.left; leftMargin: Theme.edge; verticalCenter: parent.verticalCenter }
        width: 52; height: 52
        readonly property color accent: awardsCard.awards.done === awardsCard.awards.total ? Theme.green : Theme.yellow
        color: Theme.tint(accent, 0.16)
        lobesA: 8; depthA: 0.09
        Icon { anchors.centerIn: parent; path: Icons.trophy; size: 24; color: parent.accent }
    }
    Column {
        anchors { left: awardsMark.right; leftMargin: 16; right: awardsRow.left; rightMargin: 20; verticalCenter: parent.verticalCenter }
        spacing: 9
        Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Achievements"); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textTitle; weight: Font.Medium } }
        AchievementBar { width: parent.width; done: awardsCard.awards.done ?? 0; total: awardsCard.awards.total ?? 1 }
        Text { width: parent.width; elide: Text.ElideRight; text: qsTr("%1 of %2").arg(awardsCard.awards.done).arg(awardsCard.awards.total) + (awardsCard.awards.items[0]?.done ? "  ·  " + qsTr("last: %1").arg(awardsCard.awards.items[0].name) : ""); color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
    }
    Row {
        id: awardsRow
        anchors { right: parent.right; rightMargin: Theme.edge; verticalCenter: parent.verticalCenter }
        spacing: 8
        Repeater {
            model: awardsCard.awards.items.filter(a => a.done).slice(0, Math.max(0, Math.min(6, Math.floor((awardsCard.width - 480) / 60))))
            NetImage { required property var modelData; width: 52; height: 52; radius: 12; source: Theme.picture(modelData.icon) }
        }
    }
    MouseArea { id: area; anchors.fill: parent; hoverEnabled: Input.device === "mouse"; cursorShape: Qt.PointingHandCursor; onClicked: awardsCard.opened() }
}
