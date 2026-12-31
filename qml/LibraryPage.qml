import QtQuick

// The games as a grid of covers, with search, source and sorting in the header.
Item {
    id: page
    property string title
    property string view: "all"
    property string source: "" // "", "own", or any other source
    // The stores there are games from
    readonly property var sources: ["steam", "epic", "gog", "itch", "humble", "ea", "ubisoft", "battlenet", "minecraft", "own", "rom"].filter(s => Library.hasSource(s, Library.revision))
    readonly property var consoles: Library.consoles(Library.revision)
    // One collection instead of a view
    property string collection: ""
    readonly property var about: collection === "" ? null : collection.startsWith("status:") ? { name: Theme.statusName(collection.slice(7)), auto: true, fixed: true } : Library.collections.list.find(c => c.id === collection) ?? null
    readonly property string kind: about ? "" : kinds.current
    signal leaveCollection()
    signal fillCollection()
    signal collectionMenu(Item item, real x, real y)
    signal openGame(string id)
    signal gameMenu(string id, Item item, real x, real y)
    signal addGame(var item)
    signal couch()

    // The current card is remembered by game, because the order can change under it: a game
    // moves to the front when it's played.
    property string currentId
    function select(id) { currentId = Library.leadOf(id); restore() }
    function restore() {
        const row = currentId === "" ? -1 : filter.rowOf(currentId)
        if (row >= 0 && row !== grid.currentIndex) grid.currentIndex = row
    }
    function toTop() { search.text = ""; source = ""; grid.currentIndex = 0; grid.positionViewAtBeginning() }
    function focusGrid() { if (!enabled) return; if (grid.count > 0) grid.forceActiveFocus(); else Nav.first(page) }
    function toggleFavorite() { if (grid.currentItem) Library.setFavorite(filter.idAt(grid.currentIndex), !grid.currentItem.favorite) }
    function countText(n) {
        if (kind === "soundtrack") return n === 1 ? qsTr("1 soundtrack") : qsTr("%1 soundtracks").arg(n)
        if (kind === "tool") return n === 1 ? qsTr("1 tool") : qsTr("%1 tools").arg(n)
        return n === 1 ? qsTr("1 game") : qsTr("%1 games").arg(n)
    }
    function focusSearch() { search.edit() }
    function startTyping(t) { search.startTyping(t) }
    // Esc goes back one step: out of the search text first. False when there's nothing to undo.
    function back() {
        if (search.text === "") return false
        search.text = ""
        focusGrid()
        return true
    }

    GameFilter {
        id: filter
        sourceModel: Library.games
        view: page.view
        source: page.source
        kind: page.kind
        limited: page.about !== null
        within: page.about ? Library.collections.games(page.collection, Library.revision) : []
        search: search.text
        order: Settings.order
        showHidden: Settings.showHidden
        onLayoutChanged: Qt.callLater(page.restore)
        onRowsInserted: Qt.callLater(page.restore)
        onRowsMoved: Qt.callLater(page.restore)
        onRowsRemoved: Qt.callLater(page.restore)
    }

    Item {
        id: header
        anchors { top: parent.top; left: parent.left; right: parent.right; topMargin: Theme.edge; rightMargin: Theme.edge }
        height: 56
        IconButton { id: leave; anchors.verticalCenter: parent.verticalCenter; visible: page.about !== null; icon: Icons.back; onClicked: page.leaveCollection() }
        Column {
            anchors { left: leave.visible ? leave.right : parent.left; leftMargin: leave.visible ? 14 : 0; verticalCenter: parent.verticalCenter; right: controls.left; rightMargin: 16 }
            spacing: 2
            Text {
                width: parent.width
                text: page.about ? page.about.name : page.title
                color: Theme.text
                elide: Text.ElideRight
                font { family: Theme.font; pixelSize: Theme.textHeadline; weight: Font.Medium }
            }
            Text {
                width: parent.width
                text: Library.scanning && !Library.ready ? qsTr("Looking for games…")
                    : page.countText(filter.count) + (page.source === "" ? "" : page.source === "own" ? qsTr(", your own") : page.source === "rom" ? qsTr(", for emulators") : page.source.startsWith("rom:") ? qsTr(", for %1").arg(Theme.sourceName(page.source)) : qsTr(", from %1").arg(Theme.sourceName(page.source)))
                color: Theme.textMuted
                elide: Text.ElideRight
                font { family: Theme.font; pixelSize: Theme.textSmall }
            }
        }
        Row {
            id: controls
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: 10
            Segmented {
                id: kinds
                visible: !page.about
                current: "game"
                options: [{ label: qsTr("Games"), value: "game" }, { label: qsTr("Soundtracks"), value: "soundtrack" }, { label: qsTr("Tools"), value: "tool" }]
                onPicked: v => { current = v; page.currentId = ""; grid.currentIndex = 0; grid.positionViewAtBeginning() }
            }
            TextEntry {
                id: search
                pill: true
                width: Math.max(180, Math.min(300, page.width - 850))
                icon: Icons.search
                placeholder: qsTr("Search")
                onAccepted: page.focusGrid()
            }
            IconButton {
                id: sortButton
                icon: Icons.sort
                tip: qsTr("Sort and filter")
                checked: page.source !== ""
                onClicked: sortMenu.openAt(sortButton, sortButton.width - sortMenu.width, sortButton.height + 8)
            }
            IconButton { id: dots; visible: !!page.about && !page.about.fixed; icon: Icons.dots; tip: qsTr("More"); onClicked: page.collectionMenu(dots, 0, dots.height + 8) }
            IconButton { visible: !page.about; icon: Icons.couch; tip: qsTr("Couch mode"); onClicked: page.couch() }
            Button { id: addButton; visible: !page.about; kind: "filled"; icon: Icons.plus; text: qsTr("Add game"); onClicked: page.addGame(addButton) }
            Button { visible: !!page.about && !page.about.auto; kind: "filled"; icon: Icons.plus; text: qsTr("Choose games"); onClicked: page.fillCollection() }
        }
    }

    ContextMenu {
        id: sortMenu
        items: [{ header: qsTr("Sort by") }]
            .concat([["recent", qsTr("Last played")], ["name", qsTr("Name")], ["playtime", qsTr("Most played")], ["added", qsTr("Newly added")]].concat(Library.beats.any ? [["length", qsTr("Shortest first")]] : [])
                    .map(o => ({ action: o[0], text: o[1], icon: Settings.order === o[0] ? Icons.check : "" })))
            .concat([{ separator: true }, { header: qsTr("Show") }])
            .concat([["", qsTr("Everything")]].concat(page.sources.filter(s => s !== "rom").map(s => [s, s === "own" ? qsTr("My own") : qsTr("From %1").arg(Theme.sourceName(s))]))
                    .map(o => ({ action: "source:" + o[0], text: o[1], icon: page.source === o[0] ? Icons.check : "" })))
            .concat(page.consoles.length ? [{ separator: true }, { header: qsTr("Consoles") }] : [],
                    (page.consoles.length > 1 ? [{ id: "", name: qsTr("All of them") }].concat(page.consoles) : page.consoles)
                        .map(c => ({ action: c.id ? "source:rom:" + c.id : "source:rom", text: c.name, icon: page.source === (c.id ? "rom:" + c.id : "rom") ? Icons.check : "" })))
        onTriggered: a => {
            if (a.startsWith("source:")) page.source = a.slice(7)
            else Settings.order = a
            page.currentId = "";
            grid.currentIndex = 0
            grid.positionViewAtBeginning()
        }
    }

    GridView {
        id: grid
        property bool navigable: count > 0
        property Item navItem: currentItem
        readonly property int columns: Math.max(1, Math.floor(width / (Settings.coverSize + 24)))
        anchors { top: header.bottom; left: parent.left; leftMargin: -12; right: parent.right; rightMargin: 8; bottom: parent.bottom }
        topMargin: Theme.edge
        bottomMargin: 72
        clip: true
        cellWidth: Math.floor(width / columns)
        cellHeight: Math.round(Settings.coverSize * 1.5) + 72
        model: filter
        boundsBehavior: Flickable.StopAtBounds
        cacheBuffer: 600
        highlightMoveDuration: 160
        activeFocusOnTab: true
        // Steps keep some room above and below the current row
        preferredHighlightBegin: 24
        preferredHighlightEnd: height - 72
        highlightRangeMode: GridView.ApplyRange

        WheelScroll { flickable: grid }

        Keys.onPressed: event => {
            const c = currentIndex
            let to = c
            switch (event.key) {
            case Qt.Key_Left: if (c % columns > 0) to = c - 1; break
            case Qt.Key_Right: if (c % columns < columns - 1 && c < count - 1) to = c + 1; break
            case Qt.Key_Up: if (c >= columns) to = c - columns; break
            // The last row may be short: go to its end
            case Qt.Key_Down: if (Math.floor(c / columns) < Math.floor((count - 1) / columns)) to = Math.min(count - 1, c + columns); break
            case Qt.Key_PageUp: to = Math.max(c % columns, c - columns * 2); break
            case Qt.Key_PageDown: to = Math.min(count - 1, c + columns * 2); break
            case Qt.Key_Home: to = 0; break
            case Qt.Key_End: to = count - 1; break
            case Qt.Key_Return:
            case Qt.Key_Enter: if (!event.isAutoRepeat && c >= 0) page.openGame(filter.idAt(c)); event.accepted = true; return
            case Qt.Key_Menu: if (currentItem) page.gameMenu(filter.idAt(c), currentItem, currentItem.width / 2, 60); event.accepted = true; return
            case Qt.Key_F13: page.toggleFavorite(); event.accepted = true; return
            default: event.accepted = false; return
            }
            // Holding a direction stops at the edge instead of running into the header
            event.accepted = to !== c || event.isAutoRepeat
            if (to !== c) { currentIndex = to; page.currentId = filter.idAt(to) }
        }

        delegate: GameCard {
            id: card
            width: grid.cellWidth
            height: grid.cellHeight
            coverWidth: Settings.coverSize
            current: GridView.isCurrentItem && grid.activeFocus && Input.device !== "mouse"
            onChosen: { page.currentId = gameId; grid.currentIndex = index; grid.forceActiveFocus(); page.openGame(gameId) }
            onMenu: (x, y) => { page.currentId = gameId; grid.currentIndex = index; grid.forceActiveFocus(); page.gameMenu(gameId, card, x, y) }
        }
    }

    Column {
        id: empty
        anchors.centerIn: grid
        width: Math.min(440, page.width - 80)
        spacing: 16
        visible: grid.count === 0 && Library.ready
        readonly property bool searching: search.text !== ""
        ExpressiveShape {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 112; height: 112
            lobesA: 8; depthA: 0.09
            Icon { anchors.centerIn: parent; path: empty.searching ? Icons.search : page.about ? Icons.collections : page.view === "favorites" ? Icons.star : Icons.controller; size: 48; color: Theme.primaryContainerText }
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: empty.searching ? qsTr("Nothing called “%1”").arg(search.text)
                : page.about ? qsTr("Nothing in here yet")
                : page.view === "favorites" ? qsTr("No favourites yet")
                : page.kind === "soundtrack" ? qsTr("No soundtracks here") : page.kind === "tool" ? qsTr("No tools here") : qsTr("No games here yet")
            color: Theme.text
            wrapMode: Text.Wrap
            font { family: Theme.font; pixelSize: Theme.textHeadline }
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            visible: !empty.searching && (page.about || page.kind === "game" || page.view === "favorites")
            text: page.about ? (page.about.fixed ? qsTr("Set where you are with a game on its page or in its menu.") : page.about.auto ? qsTr("Games that fit its rule show up here by themselves.") : qsTr("Choose games for it above, or add one from its menu anywhere in the library."))
                : page.view === "favorites" ? qsTr("Press Ctrl+D or X on a game to keep it here.")
                : Library.steamFolder === "" ? qsTr("Steam wasn't found. Install it and its games show up here automatically. You can also sign in to Epic Games, GOG, itch.io or Humble Bundle in Settings, or add a game of your own.")
                : qsTr("Games you install in Steam show up here automatically. You can also sign in to Epic Games, GOG, itch.io or Humble Bundle in Settings, or add your own.")
            color: Theme.textMuted
            wrapMode: Text.Wrap
            lineHeight: 1.2
            font { family: Theme.font; pixelSize: Theme.textBody }
        }
    }
}
