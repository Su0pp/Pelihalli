import QtQuick

// All achievements of one game.
Dialog {
    id: root
    property string gameId
    property var shownKeys: ({}) // hidden ones that were looked at
    readonly property var data_: opened || visible ? Library.achievements.of(gameId, Library.achievements.revision) : ({ items: [] })
    width: Math.min(760, maxWidth)
    title: qsTr("Achievements")
    initial: list
    function show(id) { gameId = id; shownKeys = ({}); Library.achievements.open(id); list.currentIndex = 0; list.positionViewAtBeginning(); open() }

    Item {
        width: parent.width
        height: 44
        Text {
            id: sum
            anchors { left: parent.left; top: parent.top }
            text: qsTr("%1 of %2").arg(root.data_.done ?? 0).arg(root.data_.total ?? 0)
            color: Theme.text
            font { family: Theme.font; pixelSize: Theme.textTitle; weight: Font.Medium }
        }
        Text {
            anchors { right: parent.right; left: sum.right; leftMargin: 16; baseline: sum.baseline }
            horizontalAlignment: Text.AlignRight
            elide: Text.ElideRight
            text: root.data_.busy ? qsTr("Looking for news…") : qsTr("%1, from %2").arg(Library.get(root.gameId).name ?? "").arg(root.data_.from ?? "")
            color: Theme.textMuted
            font { family: Theme.font; pixelSize: Theme.textSmall }
        }
        AchievementBar { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } done: root.data_.done ?? 0; total: root.data_.total ?? 1 }
    }
    ListView {
        id: list
        property bool navigable: count > 0
        property Item navItem: currentItem
        activeFocusOnTab: true
        width: parent.width
        height: Math.min(contentHeight, 560, root.maxHeight - 230)
        clip: true
        spacing: 8
        boundsBehavior: Flickable.StopAtBounds
        highlightMoveDuration: 140
        // By number, so that a refresh keeps the place
        model: root.data_.items.length
        WheelScroll { flickable: list }
        function reveal(i) {
            const entry = root.data_.items[i]
            if (!entry || !entry.hidden) return
            const now = Object.assign({}, root.shownKeys)
            now[entry.key] = true
            root.shownKeys = now
        }
        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) reveal(currentIndex) }
        Keys.onEnterPressed: reveal(currentIndex)
        Keys.onPressed: event => {
            const step = event.key === Qt.Key_PageDown ? 5 : event.key === Qt.Key_PageUp ? -5 : event.key === Qt.Key_End ? count : event.key === Qt.Key_Home ? -count : 0
            if (step) { currentIndex = Math.max(0, Math.min(count - 1, currentIndex + step)); event.accepted = true }
        }
        delegate: AchievementRow {
            required property int index
            width: list.width
            entry: root.data_.items[index] ?? ({ name: "", text: "", rarity: -1, worth: "" })
            revealed: !!root.shownKeys[entry.key]
            current: list.activeFocus && ListView.isCurrentItem
            onChosen: { list.currentIndex = index; list.reveal(index) }
        }
    }
    Button { anchors.right: parent.right; text: qsTr("Close"); onClicked: root.close() }
}
