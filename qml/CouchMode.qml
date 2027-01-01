import QtQuick
import QtQuick.Window

// The library for a screen across the room: shelves of covers over the current game's artwork,
// and everything a size up. It's laid out for 1000 units of height, or as many as the size in
// Settings asks for, and drawn as big as the window is; Theme.zoom has the popups follow.
FocusScope {
    id: couch
    signal play(string id)
    signal menu(string id, Item item, real x, real y)
    signal achievements(string id)
    signal reports(string id)
    signal news(string id, string key)
    signal screenshots(var list, int index)
    signal discard(string id)
    signal settingsMade(var page)
    property string playing: ""       // the game that's starting or running
    property bool windowSeen: false   // and whether it has shown itself
    property bool lively: true        // nothing moves while something else is in front
    signal protonMade(var page)
    signal collectionMenu(string id, Item item, real x, real y)
    signal newCollection()
    signal storageMade(Item page)
    signal dealsMade(Item page)
    signal picture(var data)
    signal surprise()
    signal shotMenu(var shot, Item item)
    function openPage(which) { sheet.show(which) } // "settings", "proton", "storage", "year" or "collections"
    function openCollection(id) { details.gameId = ""; sheet.collection = id; sheet.show("collection") }
    // After something was changed about the collections
    function backToCollections() { if (sheet.page === "collections") Qt.callLater(sheet.settle) }
    function launched() { curtain.game = Library.get(playing || details.gameId); curtain.forceActiveFocus() }
    onPlayingChanged: if (playing === "") curtain.lift()
    signal systemMenu(Item item, real x, real y)

    // Only games from here: "", "own", another source, "rom" or "rom:<console>"
    property string chosenSource: ""
    readonly property var sources: ["steam", "epic", "gog", "itch", "humble", "ea", "ubisoft", "battlenet", "minecraft", "own"].filter(s => Library.hasSource(s, Library.revision))
    readonly property var consoles: Library.consoles(Library.revision)
    readonly property string from: chosenSource !== "" && Library.hasSource(chosenSource, Library.revision) ? chosenSource : ""
    readonly property string fromName: from === "" ? qsTr("All games") : from === "own" ? qsTr("My own") : from === "rom" ? qsTr("All consoles") : from.startsWith("rom:") ? Theme.sourceName(from) : qsTr("From %1").arg(Theme.sourceName(from))
    function isFrom(id) {
        const g = Library.get(id)
        return from === "" || (from === "rom" ? !!g.emulated : from.startsWith("rom:") ? !!g.emulated && g.platform === from.slice(4) : g.source === from || (g.copies ?? []).some(c => c.source === from))
    }

    readonly property string gameId: details.shown ? details.gameId : shelfList.currentItem?.currentId ?? ""
    readonly property var game: gameId === "" ? ({}) : Library.get(gameId, Library.revision)
    readonly property real side: 50
    readonly property real shelvesAt: Math.min(360, stage.height - 372) // a whole shelf fits, at any size
    readonly property real banner: Math.min(stage.height * 0.56, stage.width / 3.1) // the shape of the artwork

    // Shelves with nothing on them aren't there. The list is only replaced when it's different,
    // because that builds all of them again.
    property var shelves: []
    readonly property var wanted: {
        const r = Library.revision, all = []
        if (search.text.trim() !== "") return [{ key: "search", title: qsTr("Results"), icon: Icons.search, view: "all", order: "name" }]
        if (Library.recent(20, r).some(g => isFrom(g.id))) all.push({ key: "recent", title: qsTr("Continue playing"), icon: Icons.playing, view: "all", order: "recent" })
        if (Library.collections.games("status:next", r).some(isFrom)) all.push({ key: "c:status:next", title: Theme.statusName("next"), icon: Icons.later, view: "all", order: "name" })
        if (favourites.count) all.push({ key: "favourites", title: qsTr("Favourites"), icon: Icons.star, view: "favorites", order: "recent" })
        for (const c of Library.collections.list)
            if (Library.collections.games(c.id, r).some(isFrom)) all.push({ key: "c:" + c.id, title: c.name, icon: Icons.collections, view: "all", order: "recent" })
        if (installed.count) all.push({ key: "installed", title: qsTr("Installed"), icon: Icons.disk, view: "installed", order: "name" })
        for (const c of consoles) if (["", "rom", "rom:" + c.id].includes(from)) all.push({ key: "s:rom:" + c.id, title: c.name, icon: Icons.handheld, view: "all", order: "name" })
        if (!from.startsWith("rom:")) all.push({ key: "all", title: fromName, icon: Icons.games, view: "all", order: "name" })
        return all
    }
    onWantedChanged: if (JSON.stringify(wanted) !== JSON.stringify(shelves)) {
        const at = shelves[shelfList.currentIndex]?.key
        shelves = wanted
        shelfList.currentIndex = Math.max(0, shelves.findIndex(s => s.key === at))
    }
    GameFilter { id: favourites; sourceModel: Library.games; view: "favorites"; source: couch.from }
    GameFilter { id: installed; sourceModel: Library.games; view: "installed"; source: couch.from }

    function landed() { curtain.lift() } // the game that was starting is gone again
    function refocus() {
        if (curtain.shown) curtain.forceActiveFocus()
        else if (details.shown || sheet.shown) { if (!Nav.closest(details.shown ? details : sheet)) couch.forceActiveFocus() }
        else shelfList.forceActiveFocus()
    }
    function begin() { search.text = ""; details.gameId = ""; sheet.page = ""; shelfList.currentIndex = 0; shelfList.forceActiveFocus() }
    function open(id) { details.show(id) }
    // Another copy of the game was chosen
    function follow(id) { if (details.shown) details.gameId = Library.leadOf(id) }
    function askMenu(id, item) { if (id !== "") couch.menu(id, item, item.width / 2, item.height / 3) }

    Component.onCompleted: { shelves = wanted; begin() }

    // Whatever isn't used further in ends up here
    Keys.onPressed: event => {
        event.accepted = true
        if (event.key === Qt.Key_F14) { if (!details.shown && !sheet.shown) search.edit() }
        else if (event.key === Qt.Key_Escape || event.key === Qt.Key_Back) {
            if (details.shown) details.close()
            else if (sheet.shown) sheet.close()
            else if (search.text !== "") begin()
            else if (shelfList.activeFocus && shelfList.currentIndex > 0) shelfList.currentIndex = 0
            else if (!shelfList.activeFocus) shelfList.forceActiveFocus()
            else couch.systemMenu(more, more.width - 260, more.height + 8)
        }
        else if (event.key === Qt.Key_Down && !details.shown && !sheet.shown) shelfList.forceActiveFocus()
        else if (event.key === Qt.Key_F13 || event.key === Qt.Key_F15 || event.key === Qt.Key_F16) { /* nothing here */ }
        else event.accepted = Nav.move(details.shown ? details : sheet.shown ? sheet : stage, event.key)
    }

    Rectangle { anchors.fill: parent; color: Theme.bg }

    // The artwork behind, changed a moment after moving on, so flicking through stays calm. It keeps
    // its own shape across the top, instead of being blown up to the whole screen.
    Item {
        id: backdrop
        width: parent.width
        height: Math.round(couch.banner * Theme.couchZoom)
        visible: !sheet.shown || details.shown
        y: details.shown ? -details.scrolled * Theme.couchZoom : 0
        property string wanted: couch.game.hero ?? ""
        property bool second: false
        // After staying on a game for a while, its screenshots take turns: the user's own, then the store's
        property var turns: []
        property int turn: 0
        function put(source) { const next = second ? one : two; next.address = source; second = !second }
        onWantedChanged: { turns = []; change.restart(); linger.restart() }
        Timer {
            id: linger
            interval: backdrop.turns.length ? 9000 : 5000
            repeat: true
            running: Settings.couchPictures && couch.visible && couch.lively && !couch.playing && !details.shown && !sheet.shown && !saver.shown && couch.gameId !== ""
            onRunningChanged: if (!running && backdrop.turns.length) { backdrop.turns = []; change.restart() }
            onTriggered: {
                if (!backdrop.turns.length) {
                    const own = Library.captures.of(couch.gameId, 0).filter(s => !s.video).slice(0, 12).map(s => Theme.art(s.path, 0))
                    const store = (Library.online.info(couch.gameId, 0).screenshots ?? []).slice(0, 8).map(s => s.full)
                    if (own.length + store.length < 2) { backdrop.turns = [""]; return } // nothing to change to
                    backdrop.turns = own.concat(store, backdrop.wanted ? [Theme.art(backdrop.wanted, 0)] : [])
                    backdrop.turn = -1
                }
                if (backdrop.turns.length < 2) return
                backdrop.turn = (backdrop.turn + 1) % backdrop.turns.length
                backdrop.put(backdrop.turns[backdrop.turn])
            }
        }
        Timer {
            id: change
            interval: 220
            onTriggered: backdrop.put(Theme.art(backdrop.wanted, 0))
        }
        component Art: Picture {
            property bool front
            anchors.fill: parent
            fillMode: Image.PreserveAspectCrop
            opacity: front && ready ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.slow } }
        }
        Art { id: one; front: !backdrop.second }
        Art { id: two; front: backdrop.second }
        // Clear on a game's own page, quieter behind the shelves
        Rectangle { anchors.fill: parent; color: Theme.bg; opacity: details.shown ? 0 : 0.35; Behavior on opacity { NumberAnimation { duration: Theme.medium } } }
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0; color: Theme.tint(Theme.bg, 0.4) }
                GradientStop { position: 0.2; color: Theme.tint(Theme.bg, 0) }
                GradientStop { position: 0.5; color: Theme.tint(Theme.bg, 0.1) }
                GradientStop { position: 1; color: Theme.bg }
            }
        }
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Theme.tint(Theme.bg, 0.6) }
                GradientStop { position: 0.45; color: Theme.tint(Theme.bg, 0) }
            }
        }
    }

    Item {
        id: stage
        width: couch.width / Theme.couchZoom
        height: couch.height / Theme.couchZoom
        scale: Theme.couchZoom
        transformOrigin: Item.TopLeft

        // Search, the menu and the time
        Row {
            id: bar
            anchors { right: parent.right; rightMargin: couch.side; top: parent.top; topMargin: 24 }
            spacing: 12
            visible: !details.shown && !sheet.shown
            Button { icon: Icons.collections; text: qsTr("Collections"); onClicked: sheet.show("collections") }
            Button {
                readonly property var job: Library.stores.jobs[Library.stores.queue[0] ?? ""]
                icon: Icons.downloads
                text: job ? qsTr("Downloads, %1 %").arg(Math.floor(job.progress * 100)) : qsTr("Downloads")
                onClicked: sheet.show("downloads")
            }
            IconButton { icon: Icons.dice; container: Theme.tint(Theme.surfaceHigh, 0.8); tip: qsTr("Surprise me"); onClicked: couch.surprise() }
            Button { id: sortButton; icon: Icons.sort; text: qsTr("Sort"); onClicked: sortMenu.openAt(sortButton, 0, sortButton.height + 8) }
            TextEntry { id: search; pill: true; width: 240; icon: Icons.search; placeholder: qsTr("Search"); color: editing ? Theme.surfaceHighest : Theme.tint(Theme.surfaceHigh, 0.8); onAccepted: shelfList.forceActiveFocus() }
            IconButton { id: more; icon: Icons.power; container: Theme.tint(Theme.surfaceHigh, 0.8); onClicked: couch.systemMenu(more, more.width - 260, more.height + 8) }
            Text {
                height: 40
                leftPadding: 8
                verticalAlignment: Text.AlignVCenter
                text: clock.now.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
                color: Theme.text
                font { family: Theme.font; pixelSize: 20; weight: Font.Medium }
                Timer { id: clock; property date now: new Date(); interval: 5000; running: couch.visible; repeat: true; triggeredOnStart: true; onTriggered: now = new Date() }
            }
        }

        // The current game
        Column {
            id: about
            anchors { left: parent.left; leftMargin: couch.side; right: parent.right; rightMargin: couch.side }
            y: couch.shelvesAt - 20 - height
            spacing: 8
            visible: !details.shown && !sheet.shown && couch.gameId !== ""
            Text {
                width: parent.width * 0.7
                text: couch.game.name ?? ""
                color: Theme.text
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
                font { family: Theme.font; pixelSize: 40; weight: Font.DemiBold }
            }
            Row {
                spacing: 10
                Icon { anchors.verticalCenter: parent.verticalCenter; path: Theme.sourceIcon(couch.game.source); size: 18; color: Theme.textDim }
                Text {
                    text: [couch.game.emulated ? Theme.sourceName("rom:" + couch.game.platform) : Theme.sourceName(couch.game.source),
                           couch.game.state === "running" ? qsTr("Playing now") : couch.game.state === "starting" ? qsTr("Starting…") : Theme.duration(couch.game.playtime ?? 0),
                           couch.game.lastPlayed > 0 && !couch.game.state ? qsTr("last played %1").arg(Theme.when(couch.game.lastPlayed).toLowerCase()) : "",
                           couch.game.installed ? "" : qsTr("not installed")].filter(t => t).join("  ·  ")
                    color: Theme.textDim
                    font { family: Theme.font; pixelSize: 16 }
                }
            }
        }

        ListView {
            id: shelfList
            property bool navigable: true
            property Item navItem: currentItem
            anchors { left: parent.left; right: parent.right; top: parent.top; topMargin: couch.shelvesAt; bottom: parent.bottom }
            clip: true
            visible: !details.shown && !sheet.shown
            model: couch.shelves
            interactive: false
            cacheBuffer: 30000 // every shelf, so each keeps its place
            highlightMoveDuration: 260
            highlightRangeMode: ListView.StrictlyEnforceRange
            preferredHighlightBegin: 0
            preferredHighlightEnd: 0
            function game() { return currentItem?.currentId ?? "" }
            Keys.onPressed: event => {
                const shelf = currentItem
                event.accepted = true
                if (!shelf) event.accepted = false
                else if (event.key === Qt.Key_Left) shelf.step(-1, event.isAutoRepeat)
                else if (event.key === Qt.Key_Right) shelf.step(1, event.isAutoRepeat)
                else if (event.key === Qt.Key_PageUp) shelf.step(-6, true)
                else if (event.key === Qt.Key_PageDown) shelf.step(6, true)
                else if (event.key === Qt.Key_Home) shelf.step(-1e6, true)
                else if (event.key === Qt.Key_End) shelf.step(1e6, true)
                else if (event.key === Qt.Key_F15) currentIndex = Math.max(0, currentIndex - 1)
                else if (event.key === Qt.Key_F16) currentIndex = Math.min(count - 1, currentIndex + 1)
                else if (event.key === Qt.Key_Down) { if (currentIndex < count - 1) ++currentIndex }
                else if (event.key === Qt.Key_Up && currentIndex > 0) --currentIndex
                else if (event.key === Qt.Key_Up) more.forceActiveFocus(Qt.BacktabFocusReason)
                else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) { if (game() !== "" && !event.isAutoRepeat) couch.open(game()) }
                else if (event.key === Qt.Key_F13) { const id = game(); if (id !== "") Library.setFavorite(id, !Library.get(id).favorite) }
                else if (event.key === Qt.Key_Menu) couch.askMenu(game(), shelf.item ?? shelf)
                else if (event.text.length === 1 && event.text > " " && event.text !== "\x7f" && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))) search.startTyping(event.text)
                else event.accepted = false
            }
            delegate: Item {
                id: shelf
                required property var modelData
                required property int index
                readonly property bool current: ListView.isCurrentItem
                readonly property alias item: covers.currentItem
                // Follows the game, as games move when they're played
                readonly property string currentId: covers.currentItem?.gameId ?? ""
                function step(by, stay) {
                    const n = covers.count, to = covers.currentIndex + by
                    if (n) covers.currentIndex = to >= 0 && to < n ? to : stay ? Math.max(0, Math.min(n - 1, to)) : by > 0 ? 0 : n - 1
                }
                width: shelfList.width
                height: 322
                opacity: current ? 1 : 0.5
                Behavior on opacity { NumberAnimation { duration: Theme.medium } }

                GameFilter {
                    id: filter
                    readonly property string key: shelf.modelData.key
                    sourceModel: Library.games
                    view: shelf.modelData.view
                    order: key === "recent" ? "recent" : Settings.couchOrder || shelf.modelData.order
                    source: key.startsWith("s:") ? key.slice(2) : couch.from
                    onSourceChanged: covers.currentIndex = 0
                    onOrderChanged: covers.currentIndex = 0
                    limited: key === "recent" || key.startsWith("c:")
                    within: key === "recent" ? Library.recent(20, Library.revision).map(g => Library.leadOf(g.id)) : key.startsWith("c:") ? Library.collections.games(key.slice(2), Library.revision) : []
                    search: key === "search" ? couch.typed : "" // `search` is this property in here
                }
                Row {
                    x: couch.side
                    spacing: 10
                    Icon { anchors.verticalCenter: parent.verticalCenter; path: shelf.modelData.icon; size: 18; color: shelf.current ? Theme.blue : Theme.textMuted }
                    Text { text: shelf.modelData.title; color: Theme.text; font { family: Theme.font; pixelSize: 17; weight: Font.Medium } }
                    Text { anchors.baseline: parent.children[1].baseline; text: covers.count > 1 ? covers.currentIndex + 1 + " / " + covers.count : ""; color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textBody } }
                }
                ListView {
                    id: covers
                    y: 42
                    width: parent.width
                    height: 270
                    orientation: ListView.Horizontal
                    interactive: false
                    spacing: 14
                    leftMargin: couch.side
                    rightMargin: couch.side
                    model: filter
                    cacheBuffer: 800
                    highlightMoveDuration: 200
                    highlightRangeMode: ListView.ApplyRange
                    preferredHighlightBegin: couch.side
                    preferredHighlightEnd: width - couch.side - 120
                    delegate: CouchCard {
                        width: 162
                        height: 243
                        y: 12
                        current: shelf.current && ListView.isCurrentItem && shelfList.activeFocus
                        onChosen: { shelfList.currentIndex = shelf.index; covers.currentIndex = index; shelfList.forceActiveFocus(); couch.open(gameId) }
                        onMenu: { shelfList.currentIndex = shelf.index; covers.currentIndex = index; shelfList.forceActiveFocus(); couch.askMenu(gameId, this) }
                    }
                    Text { anchors { left: parent.left; leftMargin: couch.side; top: parent.top; topMargin: 24 } visible: covers.count === 0; text: couch.typed.trim() !== "" ? qsTr("Nothing here has that name.") : qsTr("No games here yet"); color: Theme.textMuted; font { family: Theme.font; pixelSize: 16 } }
                }
            }
            // Wheel: from shelf to shelf, or along one with Shift
            WheelHandler {
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                property real gathered: 0
                onWheel: event => {
                    const along = event.modifiers & Qt.ShiftModifier || event.angleDelta.x !== 0
                    gathered += event.angleDelta.x || event.angleDelta.y
                    if (Math.abs(gathered) < 120) return
                    const by = gathered > 0 ? -1 : 1
                    gathered = 0
                    if (along) shelfList.currentItem?.step(by, true)
                    else shelfList.currentIndex = Math.max(0, Math.min(shelfList.count - 1, shelfList.currentIndex + by))
                }
            }
        }

        // Collections, downloads, Proton and settings, the same pages as in the window, stopped short of the hints
        FocusScope {
            id: sheet
            property string page: "" // "collections", "collection", "downloads", "proton", "settings", "storage" or "year"
            property string collection
            readonly property bool shown: page !== ""
            readonly property Item list: loader.item
            function show(which) {
                page = which
                if (which === "collections") { list.look(); list.currentId = collection }
                else if (which === "proton") list.look()
                else if (which === "storage") list.reset()
                settle()
            }
            // Where it was, on pages that know
            function settle() {
                if (!(page === "collections" ? list.focusCurrent() : ["collection", "captures", "deals", "news"].includes(page) && list.refocus()) && !Nav.first(list)) forceActiveFocus()
            }
            function close() {
                if (page === "collection") { show("collections"); return }
                page = ""
                collection = ""
                shelfList.forceActiveFocus()
            }
            anchors { fill: parent; bottomMargin: Input.device === "gamepad" ? 46 : 0 }
            visible: shown && !details.shown
            enabled: visible
            Keys.onPressed: event => {
                if (Nav.move(sheet, event.key)) event.accepted = true
                else if (event.key === Qt.Key_Down) { list.toEnd(); event.accepted = true }
                else event.accepted = event.key === Qt.Key_Menu
            }
            Loader {
                id: loader
                readonly property real edge: ["settings", "proton", "storage", "year"].includes(sheet.page) ? Math.max(couch.side, (sheet.width - 1100) / 2) : couch.side // these are a column
                anchors { fill: parent; leftMargin: edge - 6; rightMargin: edge - Theme.edge }
                sourceComponent: ({ collections: collectionsPage, collection: collectionPage, downloads: downloadsPage, proton: protonPage, settings: settingsPage, storage: storagePage, captures: capturesPage, deals: dealsPage, news: newsPage, year: yearPage })[sheet.page] ?? null
            }
            Component {
                id: collectionsPage
                CollectionsPage {
                    onOpenCollection: id => couch.openCollection(id)
                    onCollectionMenu: (id, item, x, y) => { currentId = id; couch.collectionMenu(id, item, x, y) }
                    onNewCollection: couch.newCollection()
                    onSurprise: couch.surprise()
                }
            }
            Component {
                id: collectionPage
                CouchGrid {
                    collectionId: sheet.collection
                    order: Settings.couchOrder || "recent"
                    source: couch.from
                    onOpenGame: id => couch.open(id)
                    onGameMenu: (id, item) => couch.askMenu(id, item)
                    onFavourite: id => Library.setFavorite(id, !Library.get(id).favorite)
                    onSort: button => sortMenu.openAt(button, button.width - sortMenu.width, button.height + 8)
                }
            }
            Component { id: dealsPage; DealsPage { Component.onCompleted: couch.dealsMade(this) } }
            Component { id: newsPage; NewsPage { onOpenPost: (id, key) => couch.news(id, key); onOpenGame: id => couch.open(id) } }
            Component { id: capturesPage; CapturesPage { onShow: (list, i) => couch.screenshots(list, i); onShotMenu: (shot, item) => couch.shotMenu(shot, item) } }
            Component { id: storagePage; StoragePage { Component.onCompleted: couch.storageMade(this) } }
            Component { id: yearPage; YearPage { backButton: false; onOpenGame: id => couch.open(id); onPicture: data => couch.picture(data) } }
            Component { id: protonPage; ProtonPage { Component.onCompleted: couch.protonMade(this) } }
            Component { id: downloadsPage; DownloadsPage { onOpenGame: id => couch.open(id); onDiscard: id => couch.discard(id) } }
            Component { id: settingsPage; SettingsPage { Component.onCompleted: couch.settingsMade(this) } }
        }

        // One game, once it's chosen
        FocusScope {
            id: details
            property string gameId
            readonly property bool shown: gameId !== ""
            readonly property var game: shown ? Library.get(gameId, Library.revision) : ({})
            readonly property var info: shown ? Library.online.info(gameId, Library.online.revision) : ({})
            readonly property var awards: shown ? Library.achievements.of(gameId, Library.achievements.revision) : ({ total: 0, items: [] })
            readonly property var compat: shown ? Library.compat.info(gameId, Library.compat.revision + Library.online.revision) : ({})
            readonly property var own: shown ? Library.captures.of(gameId, Library.captures.revision).slice(0, 30) : []
            readonly property var job: Library.stores.jobs[gameId]
            readonly property var mods: shown && Library.mods.covers(gameId, Library.revision) ? Library.mods.state(gameId, Library.mods.revision) : ({})
            readonly property var saves: shown ? Library.saves.state(gameId, Library.saves.revision) : ({})
            readonly property string state_: game.state ?? ""
            readonly property bool steam: game.source === "steam"
            function show(id) { gameId = id; scroller.contentY = 0; Library.online.open(id); Library.compat.open(id); Library.achievements.open(id); Library.beats.open(id); Library.news.open(id); playButton.forceActiveFocus(Qt.TabFocusReason) }
            function choose(id) { Library.prefer(gameId, id); gameId = id; Library.online.open(id); Library.compat.open(id); Library.achievements.open(id); Library.beats.open(id); Library.news.open(id) }
            function close() { gameId = ""; if (sheet.shown) sheet.settle(); else shelfList.forceActiveFocus() }
            readonly property real scrolled: scroller.contentY
            onGameChanged: if (shown && game.id === undefined) close()
            onInfoChanged: if (shown) Library.compat.open(gameId) // which game it is on Steam may only be known now
            anchors.fill: parent
            visible: opacity > 0
            enabled: shown
            opacity: shown ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.fast } }
            Keys.onPressed: event => {
                event.accepted = true
                if (event.key === Qt.Key_Menu) couch.askMenu(gameId, moreButton)
                else if (event.key === Qt.Key_F13) Library.setFavorite(gameId, !game.favorite)
                else event.accepted = false
            }

            Flickable {
                id: scroller
                anchors.fill: parent
                contentHeight: about_.y + about_.height + 110
                boundsBehavior: Flickable.StopAtBounds
                WheelScroll { flickable: scroller }
                Image {
                    id: logo
                    x: couch.side
                    y: couch.banner - height - 34
                    width: 380; height: Math.min(170, couch.banner * 0.42)
                    visible: status === Image.Ready
                    fillMode: Image.PreserveAspectFit
                    horizontalAlignment: Image.AlignLeft
                    verticalAlignment: Image.AlignBottom
                    source: details.shown ? Theme.file(details.game.logo) : ""
                    sourceSize.width: 760 * Screen.devicePixelRatio // the same at every size, so it isn't loaded again
                    mipmap: true
                    asynchronous: true
                }
                Text {
                    x: couch.side
                    y: couch.banner - height - 30
                    width: parent.width * 0.75
                    visible: !logo.visible
                    text: details.game.name ?? ""
                    color: Theme.text
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    font { family: Theme.font; pixelSize: 48; weight: Font.DemiBold }
                }
                Column {
                    id: about_
                    x: couch.side
                    y: couch.banner - 6
                    width: parent.width - 2 * couch.side
                    spacing: 22
                    Row {
                        spacing: 12
                    Button {
                        id: playButton
                        kind: "filled"
                        large: true
                        height: 50
                        property bool atTop: true
                        enabled: details.job ? details.job.step !== "stopping" && details.job.action !== "uninstall" : !!details.game.startable || !details.game.installed
                        accent: details.job ? Theme.red : details.state_ === "" ? Theme.blue : details.steam && details.state_ === "running" ? Theme.green : Theme.red
                        icon: details.job || details.state_ !== "" ? Icons.stop : details.game.installed ? Icons.play : Icons.download
                        text: details.job ? qsTr("Stop") : details.state_ === "starting" ? qsTr("Starting…") : details.state_ === "stopping" ? qsTr("Force stop")
                            : details.state_ === "running" ? (details.steam ? qsTr("Playing now") : qsTr("Stop"))
                            : details.game.installed ? qsTr("Play") : details.game.partial ? qsTr("Continue installing") : qsTr("Install")
                        onClicked: {
                            if (details.job) Library.stores.cancel(details.gameId)
                            else if (details.state_ === "") couch.play(details.gameId)
                            else if (!details.steam || details.state_ === "starting") Library.stop(details.gameId)
                        }
                    }
                        IconButton { property bool atTop: true; size: 50; iconSize: 24; checked: !!details.game.favorite; icon: details.game.favorite ? Icons.star : Icons.starOutline; onClicked: Library.setFavorite(details.gameId, !details.game.favorite) }
                        IconButton { id: moreButton; property bool atTop: true; size: 50; iconSize: 24; icon: Icons.dots; onClicked: couch.askMenu(details.gameId, moreButton) }
                        Item { width: 6; height: 1 }
                        Repeater {
                            model: [[qsTr("Last played"), Theme.when(details.game.lastPlayed ?? 0)], [qsTr("Playtime"), Theme.duration(details.game.playtime ?? 0)],
                                    [qsTr("From"), details.game.emulated ? Theme.sourceName("rom:" + details.game.platform) : Theme.sourceName(details.game.source)]]
                            Column {
                                required property var modelData
                                anchors.verticalCenter: parent.verticalCenter
                                rightPadding: 14
                                spacing: 2
                                Text { text: modelData[0]; color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall; weight: Font.Medium } }
                                Text { text: modelData[1]; color: Theme.text; font { family: Theme.font; pixelSize: Theme.textTitle } }
                            }
                        }
                    }
                    Row {
                        id: stores
                        readonly property var copies: details.game.copies ?? []
                        visible: copies.length > 1
                        spacing: 10
                        Text { height: 40; rightPadding: 4; verticalAlignment: Text.AlignVCenter; text: details.game.versions ? qsTr("Version") : qsTr("Play from"); color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textBody } }
                        Repeater {
                            model: stores.copies.length
                            Chip {
                                required property int index
                                readonly property var copy: stores.copies[index] ?? ({})
                                icon: Theme.sourceIcon(copy.source ?? "")
                                text: copy.label || Theme.sourceName(copy.source ?? "")
                                note: copy.installed && !details.game.versions ? qsTr("installed") : ""
                                checked: copy.id === details.gameId
                                onClicked: if (!checked) details.choose(copy.id)
                            }
                        }
                    }
                    Row {
                        readonly property string needs: details.game.emulated && Library.emulators.list ? Library.emulators.needs(details.game.platform, details.game.proton ?? "") : ""
                        visible: needs !== ""
                        spacing: 10
                        Icon { path: Icons.shieldAlert; size: 22; color: Theme.orange }
                        Text { width: 900; text: parent.needs; color: Theme.textDim; wrapMode: Text.Wrap; textFormat: Text.PlainText; font { family: Theme.font; pixelSize: Theme.textBody } }
                    }
                    Flow { // takes no room without any
                        width: parent.width
                        spacing: 10
                        readonly property bool rated: !!details.compat.tier && details.game.platform !== "linux"
                        id: ratings
                        StatChip { visible: !!details.game.instance; icon: Icons.cube; label: "Minecraft"; value: details.game.instance ?? "" }
                        StatChip { visible: !!details.game.windows; icon: Icons.proton; label: qsTr("Runs with"); value: Proton.nameOf(details.game.proton || Settings.defaultProton) }
                        StatChip { visible: !!details.saves.supported && !!details.game.installed; icon: Theme.savesIcon(details.saves); label: qsTr("Cloud saves"); value: Theme.savesText(details.saves) }
                        StatChip { visible: (details.mods.count ?? 0) > 0; icon: Icons.puzzle; label: qsTr("Mods"); value: !details.mods.on ? qsTr("off") : details.mods.updates ? qsTr("%1, %2 to update").arg(details.mods.count).arg(details.mods.updates) : details.mods.count }
                        StatChip {
                            visible: ratings.rated
                            icon: Icons.trophy; iconColor: Theme.tierColor(details.compat.tier)
                            label: "ProtonDB"
                            value: Theme.rating(details.compat)
                        }
                        StatChip {
                            visible: !!details.compat.antiCheat
                            icon: ["broken", "denied", "planned"].includes(details.compat.antiCheat) ? Icons.shieldAlert : Icons.shieldCheck
                            iconColor: Theme.antiCheatColor(details.compat.antiCheat)
                            label: details.compat.names ?? ""; value: Theme.antiCheatName(details.compat.antiCheat)
                        }
                    }
                    Column {
                        visible: !!details.job
                        spacing: 8
                        Text { text: details.job ? Theme.jobText(details.job, true) : ""; color: Theme.textDim; font { family: Theme.font; pixelSize: Theme.textBody } }
                        AchievementBar { width: 520; done: 1000 * (details.job?.progress ?? 0); total: 1001 }
                    }
                    Text {
                        width: Math.min(parent.width, 900)
                        visible: details.info.state === "ready" && text !== ""
                        text: details.info.description ?? ""
                        color: Theme.textDim
                        wrapMode: Text.Wrap
                        lineHeight: 1.3
                        font { family: Theme.font; pixelSize: Theme.textTitle }
                    }
                    AchievementsCard { visible: details.awards.total > 0; width: Math.min(parent.width, 900); awards: details.awards; onOpened: couch.achievements(details.gameId) }
                    ReportCard { width: Math.min(parent.width, 900); height: implicitHeight; gameId: details.gameId; onOpened: couch.reports(details.gameId) }
                    BeatCard { width: Math.min(parent.width, 900); height: implicitHeight; gameId: details.gameId; played: details.game.playtime ?? 0 }
                    NewsCard { width: Math.min(parent.width, 900); height: implicitHeight; gameId: details.gameId; onOpened: key => couch.news(details.gameId, key) }
                    NoteBox { width: Math.min(parent.width, 900); height: implicitHeight; gameId: details.gameId; limit: 340; textSize: Theme.textTitle }
                    Grid {
                        columns: 2
                        columnSpacing: 24
                        rowSpacing: 8
                        visible: details.info.state === "ready" && facts.count > 0
                        Repeater {
                            id: facts
                            // Flat pairs of label and value, so the grid lines them up
                            model: details.info.state !== "ready" ? [] : [[qsTr("Developer"), details.info.developers], [qsTr("Publisher"), details.info.publishers], [qsTr("Released"), details.info.released],
                                    [qsTr("Genres"), details.info.genres], [details.info.scoreFrom, details.info.score > 0 ? qsTr("%1 / 100").arg(details.info.score) : ""]].filter(p => p[1]).reduce((all, p) => all.concat(p), [])
                            Text {
                                required property var modelData
                                required property int index
                                width: index % 2 ? Math.min(implicitWidth, 700) : implicitWidth
                                text: modelData
                                color: index % 2 ? Theme.textDim : Theme.textMuted
                                elide: Text.ElideRight
                                font { family: Theme.font; pixelSize: Theme.textTitle }
                            }
                        }
                    }
                    SpecsCard {
                        width: Math.min(parent.width, 900)
                        height: implicitHeight
                        needs: details.info.needs ?? ({})
                        runsNatively: details.game.platform === "linux" || (!details.game.windows && !details.game.proton && needs.linux !== undefined)
                        installed: !!details.game.installed
                    }
                    Text { visible: details.own.length > 0; text: qsTr("Your screenshots"); color: Theme.textDim; font { family: Theme.font; pixelSize: Theme.textTitle; weight: Font.Medium } }
                    ScreenshotStrip { x: -couch.side; width: details.width; side: couch.side; shots: details.own; onChosen: i => couch.screenshots(details.own, i) }
                    ScreenshotStrip { x: -couch.side; width: details.width; side: couch.side; shots: details.info.screenshots ?? []; onChosen: i => couch.screenshots(details.info.screenshots, i) }
                }
            }
        }

        // Along the bottom, so it isn't in front of a shelf
        Rectangle {
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: 46
            color: Theme.surface
            visible: Input.device === "gamepad"
            PadHint { anchors { left: parent.left; leftMargin: couch.side; verticalCenter: parent.verticalCenter } button: "view"; text: qsTr("Leave couch mode") }
            Row {
                anchors { right: parent.right; rightMargin: couch.side; verticalCenter: parent.verticalCenter }
                spacing: 18
                readonly property bool onShelves: !details.shown && !sheet.shown
                PadHint { visible: parent.onShelves; button: "shoulders"; text: qsTr("Shelf") }
                PadHint { visible: parent.onShelves; button: "y"; text: qsTr("Search") }
                PadHint { visible: parent.onShelves || details.shown || sheet.page === "collection"; button: "x"; text: qsTr("Favourite") }
                PadHint { visible: parent.onShelves || details.shown || sheet.page.startsWith("collection"); button: "menu"; text: qsTr("Menu") }
                PadHint { button: "confirm"; text: qsTr("Choose") }
                PadHint { button: "back"; text: qsTr("Back") }
            }
        }
    }
    readonly property string typed: search.text

    ContextMenu {
        id: sortMenu
        width: 280
        items: [{ header: qsTr("Sort by") }].concat([["", qsTr("Automatic")], ["recent", qsTr("Last played")], ["name", qsTr("Name")], ["playtime", qsTr("Most played")], ["added", qsTr("Newly added")]].concat(Library.beats.any ? [["length", qsTr("Shortest first")]] : [])
            .map(o => ({ action: "by:" + o[0], text: o[1], icon: Settings.couchOrder === o[0] ? Icons.check : "" })))
            .concat([{ separator: true }, { header: qsTr("Show") }],
                    [["", qsTr("Everything")]].concat(couch.sources.map(s => [s, s === "own" ? qsTr("My own") : qsTr("From %1").arg(Theme.sourceName(s))]))
                        .map(o => ({ action: "from:" + o[0], text: o[1], icon: couch.from === o[0] ? Icons.check : "" })))
            .concat(couch.consoles.length ? [{ separator: true }, { header: qsTr("Consoles") }] : [],
                    (couch.consoles.length > 1 ? [{ id: "", name: qsTr("All of them") }].concat(couch.consoles) : couch.consoles)
                        .map(c => ({ action: c.id ? "from:rom:" + c.id : "from:rom", text: c.name, icon: couch.from === (c.id ? "rom:" + c.id : "rom") ? Icons.check : "" })))
        onTriggered: action => {
            if (action.startsWith("from:")) { couch.chosenSource = action.slice(5); if (!sheet.shown) shelfList.currentIndex = 0 }
            else Settings.couchOrder = action.slice(3)
        }
    }

    CouchSaver { id: saver; anchors.fill: parent; z: 10 }
    Timer {
        id: resting
        interval: Settings.couchSaver * 60000
        running: Settings.couchSaver > 0 && couch.lively && couch.playing === "" && !saver.shown
        onTriggered: if (couch.activeFocus) saver.start(); else restart() // not over a question
    }
    Connections { target: Input; function onUsed() { if (saver.shown) wake.start(); else resting.restart() } }
    Timer { id: wake; interval: 60; onTriggered: saver.stop() } // after the press that did it
    onLivelyChanged: if (!lively) saver.stop()
    // In front of it all from pressing Play until the game shows itself
    FocusScope {
        id: curtain
        property var game: ({})
        property bool shown: false
        readonly property var now: game.id ? Library.get(couch.playing || game.id, Library.revision) : ({})
        onActiveFocusChanged: if (activeFocus) shown = true
        function lift() { if (!shown) return; shown = false; if (details.shown) playButton.forceActiveFocus(); else shelfList.forceActiveFocus() }
        anchors.fill: parent
        visible: opacity > 0
        opacity: shown ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.slow; easing.type: Easing.InOutQuad } }
        Keys.onPressed: event => { event.accepted = true; if (event.key === Qt.Key_Escape || event.key === Qt.Key_Back) lift() }
        MouseArea { anchors.fill: parent; hoverEnabled: true; onClicked: curtain.lift(); onWheel: {} }

        Rectangle { anchors.fill: parent; color: Theme.bg }
        Picture {
            id: art
            anchors.fill: parent
            path: curtain.visible ? curtain.game.hero ?? "" : ""
            opacity: ready ? 0.45 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.slow } }
        }
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0; color: Theme.tint(Theme.bg, 0.3) }
                GradientStop { position: 0.5; color: Theme.tint(Theme.bg, 0.1) }
                GradientStop { position: 1; color: Theme.bg }
            }
        }
        Column {
            anchors.centerIn: parent
            scale: Theme.couchZoom
            spacing: 44
            Image {
                id: curtainLogo
                anchors.horizontalCenter: parent.horizontalCenter
                width: 460; height: 200
                visible: status === Image.Ready
                fillMode: Image.PreserveAspectFit
                source: curtain.visible ? Theme.file(curtain.game.logo) : ""
                sourceSize.width: 920 * Screen.devicePixelRatio
                mipmap: true
                asynchronous: true
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: !curtainLogo.visible
                width: Math.min(implicitWidth, 900)
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: curtain.game.name ?? ""
                color: Theme.text
                font { family: Theme.font; pixelSize: 48; weight: Font.DemiBold }
            }
            Column {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 18
                ExpressiveShape {
                    id: busy
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 56; height: 56
                    color: Theme.blue
                    lobesA: 5; depthA: 0.14; lobesB: 9; depthB: 0.1
                    readonly property bool turning: curtain.shown && couch.lively
                    NumberAnimation on spin { running: busy.turning; from: 0; to: 360; duration: 4200; loops: Animation.Infinite }
                    SequentialAnimation on morph {
                        running: busy.turning
                        loops: Animation.Infinite
                        NumberAnimation { to: 1; duration: 700; easing.type: Easing.InOutQuad }
                        NumberAnimation { to: 0; duration: 700; easing.type: Easing.InOutQuad }
                    }
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: curtain.now.id && Library.saves.state(curtain.now.id, Library.saves.revision).busy ? qsTr("Syncing saves…")
                        : couch.windowSeen ? qsTr("Playing now") : qsTr("Starting…")
                    color: Theme.textDim
                    font { family: Theme.font; pixelSize: Theme.textTitle }
                }
            }
        }
        PadHint {
            anchors { right: parent.right; bottom: parent.bottom; margins: 30 * Theme.couchZoom }
            visible: Input.device === "gamepad"
            scale: Theme.couchZoom
            transformOrigin: Item.BottomRight
            button: "back"; text: qsTr("Back to Pelihalli")
        }
    }
}
