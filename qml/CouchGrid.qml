import QtQuick

// One collection in couch mode: all of its covers at once.
FocusScope {
    id: page
    property string collectionId
    property string order: "recent"
    property string source: ""
    readonly property var about: Library.collections.list.find(c => c.id === collectionId)
    readonly property string status: collectionId.startsWith("status:") ? collectionId.slice(7) : ""
    signal openGame(string id)
    signal gameMenu(string id, Item item)
    signal sort(Item button)
    signal favourite(string id)

    function toEnd() {}
    function refocus() { if (grid.count) grid.forceActiveFocus(); else sortButton.forceActiveFocus(Qt.TabFocusReason); return true }
    onSourceChanged: { grid.currentIndex = 0; grid.positionViewAtBeginning() }
    onOrderChanged: { grid.currentIndex = 0; grid.positionViewAtBeginning() }

    GameFilter {
        id: filter
        sourceModel: Library.games
        view: "all"
        order: page.order
        source: page.source
        limited: true
        within: Library.collections.games(page.collectionId, Library.revision)
    }
    Column {
        id: header
        anchors { left: parent.left; leftMargin: 6; top: parent.top; topMargin: Theme.edge; right: sortButton.left; rightMargin: 16 }
        spacing: 2
        Text { width: parent.width; elide: Text.ElideRight; text: page.status ? Theme.statusName(page.status) : page.about?.name ?? ""; color: Theme.text; font { family: Theme.font; pixelSize: Theme.textHeadline; weight: Font.Medium } }
        Text { text: grid.count === 1 ? qsTr("1 game") : qsTr("%1 games").arg(grid.count); color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
    }
    Button {
        id: sortButton
        anchors { right: parent.right; rightMargin: Theme.edge; verticalCenter: header.verticalCenter }
        icon: Icons.sort
        text: qsTr("Sort")
        onClicked: page.sort(sortButton)
    }
    GridView {
        id: grid
        property bool navigable: count > 0
        property Item navItem: currentItem
        readonly property int columns: Math.max(1, Math.floor((width - 16) / 178))
        anchors { left: parent.left; leftMargin: -10; right: parent.right; rightMargin: Theme.edge - 14; top: header.bottom; topMargin: 6; bottom: parent.bottom }
        clip: true
        focus: true
        leftMargin: 8
        rightMargin: 8
        cellWidth: Math.floor((width - 16) / columns)
        cellHeight: Math.round((cellWidth - 16) * 1.5) + 22
        topMargin: 20
        bottomMargin: 40
        boundsBehavior: Flickable.StopAtBounds
        highlightMoveDuration: 160
        cacheBuffer: 600
        model: filter
        WheelScroll { flickable: grid }
        readonly property string gameId: currentItem?.gameId ?? ""
        Keys.onPressed: event => {
            event.accepted = true
            if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) && gameId !== "") { if (!event.isAutoRepeat) page.openGame(gameId) }
            else if (event.key === Qt.Key_Menu && currentItem) page.gameMenu(gameId, currentItem)
            else if (event.key === Qt.Key_F13 && gameId !== "") page.favourite(gameId)
            else if (event.key === Qt.Key_PageDown) currentIndex = Math.min(count - 1, currentIndex + 2 * columns)
            else if (event.key === Qt.Key_PageUp) currentIndex = Math.max(0, currentIndex - 2 * columns)
            else if (event.key === Qt.Key_Home) currentIndex = 0
            else if (event.key === Qt.Key_End) currentIndex = count - 1
            // The last row may be shorter
            else if (event.key === Qt.Key_Down && currentIndex + columns >= count && Math.floor(currentIndex / columns) < Math.floor((count - 1) / columns)) currentIndex = count - 1
            else event.accepted = false
        }
        delegate: Item {
            id: cell
            required property int index
            required property string gameId
            required property string gameName
            required property string gameSource
            required property string cover
            required property bool installed
            required property bool favorite
            required property string gameState
            width: grid.cellWidth
            height: grid.cellHeight
            z: GridView.isCurrentItem ? 1 : 0
            CouchCard {
                x: 8
                width: grid.cellWidth - 16
                height: Math.round(width * 1.5)
                index: cell.index
                gameId: cell.gameId; gameName: cell.gameName; gameSource: cell.gameSource; cover: cell.cover
                installed: cell.installed; favorite: cell.favorite; gameState: cell.gameState
                current: cell.GridView.isCurrentItem && grid.activeFocus
                onChosen: { grid.currentIndex = cell.index; grid.forceActiveFocus(); page.openGame(gameId) }
                onMenu: { grid.currentIndex = cell.index; grid.forceActiveFocus(); page.gameMenu(gameId, this) }
            }
        }
    }
    Text { anchors.centerIn: parent; visible: grid.count === 0; text: qsTr("There are no games in here yet"); color: Theme.textMuted; font { family: Theme.font; pixelSize: 17 } }
}
