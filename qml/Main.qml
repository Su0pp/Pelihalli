import QtQuick
import QtQuick.Window
import QtQuick.Layouts

Window {
    id: win
    property bool wantFullscreen: false
    readonly property alias keyboard: osk // used by TextEntry
    width: 1320
    height: 860
    minimumWidth: 940
    minimumHeight: 600
    property string firstGame: "" // started only to play this one, without a window
    visible: firstGame === ""
    title: "Pelihalli"
    color: Theme.bg

    readonly property var pageInfo: [
        { icon: Icons.games, label: qsTr("Library"), page: 0 },
        { icon: Icons.disk, label: qsTr("Installed"), page: 1 },
        { icon: Icons.star, label: qsTr("Favourites"), page: 2 },
        { icon: Icons.collections, label: qsTr("Collections"), page: 3 },
        { icon: Icons.downloads, label: qsTr("Downloads"), page: 4 },
        { icon: Icons.chart, label: qsTr("Stats"), page: 5 },
        { icon: Icons.proton, label: qsTr("Proton"), page: 6 },
        { icon: Icons.cog, label: qsTr("Settings"), page: 7, bottom: true }
    ]
    readonly property Item other: page === 3 ? collections : page === 4 ? downloads : page === 5 ? stats : page === 6 ? proton : settings
    property int page: 0
    property bool settled: false
    property string collection: "" // the one that's open on its page
    readonly property bool inLibrary: page < 3 || collection !== ""
    function go(i) {
        if (gamePage.shown) gamePage.close()
        collection = ""
        page = i
        if (inLibrary) library.focusGrid()
        else { other.reset(); if (!(page === 3 && collections.focusCurrent()) && !Nav.first(other)) rail.focusCurrent() }
    }
    function openStatus(id, item, x, y) {
        const now = Library.get(id).status
        menu.gameId = id
        submenu.items = Theme.statuses.map(s => ({ text: Theme.statusName(s) + (s === now ? "  ✓" : ""), icon: Theme.statusIcon(s), action: "status:" + s }))
            .concat(now ? [{ separator: true }, { text: qsTr("Take out of the backlog"), icon: Icons.close, action: "status:" }] : [])
        submenu.openAt(item, x, y)
    }
    function openCollection(id) { collection = id; library.currentId = ""; library.toTop(); library.focusGrid() }
    function leaveCollection() { collections.currentId = collection; collection = ""; if (!collections.focusCurrent() && !Nav.first(collections)) rail.focusCurrent() }
    function collectionMenu(id, item, x, y) {
        const list = Library.collections.list, i = list.findIndex(c => c.id === id)
        if (i < 0) return
        groupMenu.collectionId = id
        groupMenu.items = (list[i].auto ? [] : [{ text: qsTr("Choose games…"), icon: Icons.plus, action: "fill" }]).concat([
            { text: list[i].auto ? qsTr("Change the rule…") : qsTr("Rename…"), icon: Icons.pencil, action: "edit" },
            { text: qsTr("Move earlier"), icon: Icons.left, action: "earlier", enabled: i > 0 },
            { text: qsTr("Move later"), icon: Icons.right, action: "later", enabled: i < list.length - 1 }, { separator: true },
            { text: qsTr("Delete"), icon: Icons.trash, action: "delete", danger: true }])
        groupMenu.openAt(item, x, y)
    }
    // Up and down stay in the rail or on the page; left and right cross between them
    function moveFocus(key) {
        if (key === Qt.Key_Left || key === Qt.Key_Right) return Nav.move(root, key)
        const here = rail.activeFocus ? rail : inLibrary ? library : other
        if (Nav.move(here, key)) return true
        if (!inLibrary && !rail.activeFocus && key === Qt.Key_Down) here.toEnd()
        return false
    }
    // Back from the tray, or in front of other windows. One that's open somewhere else is closed for a
    // moment, which brings it to the workspace that's being looked at.
    property bool wasFullscreen: false
    function present() {
        onlyGame = false
        if (visible && active) return
        if (visible) hideWindow()
        if (wasFullscreen) showFullScreen(); else show()
        raise()
        requestActivate()
    }
    function hideWindow() { wasFullscreen = visibility === Window.FullScreen; hide() }
    onClosing: event => {
        if (Settings.closeToTray && trayLoader.item) { event.accepted = false; hideWindow() }
        else Qt.exit(0) // quit() would ask the window to close first, and end up here again
    }
    // `pelihalli --play`: without a window of its own, and gone again after the game when it was
    // only started for that
    property bool onlyGame: false
    function playNamed(what) {
        const id = Library.findGame(what)
        if (id) { play(id); return }
        present()
        snackbar.show(qsTr("There's no game called %1").arg(what), true)
    }
    Timer {
        property int quiet: 0 // saves are copied a few seconds after a game ends
        running: win.onlyGame && !win.visible
        interval: 4000
        repeat: true
        onRunningChanged: quiet = 0
        onTriggered: { quiet = Library.idle() ? quiet + 1 : 0; if (quiet >= 3) Qt.exit(0) }
    }
    TrayHost { id: tray }
    Loader {
        id: trayLoader
        active: Settings.trayIcon && tray.ready
        sourceComponent: TrayIcon {
            host: tray
            recent: Library.recent(5, Library.revision)
            onShow: win.present()
            onGo: page => { win.present(); win.go(page) }
            onPlay: id => win.play(id)
        }
    }
    function toggleFullscreen() { visibility = visibility === Window.FullScreen ? Window.Windowed : Window.FullScreen }

    // Colours: Tokyo Night or from the wallpaper on this window's screen (same engine as Kansio and Kuva)
    Binding { target: Theme; property: "pal"; value: ColorScheme.colors }
    Binding { target: Library; property: "merging"; value: Settings.mergeCopies }
    Binding { target: ColorScheme; property: "mode"; value: Settings.colorMode }
    Binding { target: ColorScheme; property: "screenName"; value: win.screen ? win.screen.name : "" }
    Component.onCompleted: {
        ColorScheme.refresh()
        if (firstGame !== "") {
            wasFullscreen = Settings.startFullscreen
            onlyGame = true
            Qt.callLater(() => playNamed(firstGame))
        } else if (wantFullscreen || Settings.startFullscreen) {
            visibility = Window.FullScreen
        }
        library.focusGrid()
    }

    function play(id) {
        const g = Library.get(id)
        if (!g.installed && (g.source === "epic" || g.source === "gog")) {
            present()
            if (g.partial) Library.stores.resume(id)
            else installDialog.ask(id)
            return
        }
        const problem = Library.play(id)
        if (problem) present() // it may have been started from the tray
        if (problem !== "notExecutable") return
        confirm.icon = Icons.shield
        confirm.accent = Theme.yellow
        confirm.ask(qsTr("Allow this file to run?"),
                    qsTr("%1 isn't marked as a program, which is normal for downloaded files. Only allow it if you trust where it came from.").arg(Library.get(id).path),
                    qsTr("Allow and play"), () => { if (Library.makeExecutable(id)) Library.play(id) })
    }
    function askUninstall(id) {
        const g = Library.get(id)
        confirm.icon = Icons.trash
        confirm.accent = Theme.red
        confirm.ask(g.installed ? qsTr("Uninstall %1?").arg(g.name) : qsTr("Delete the download of %1?").arg(g.name),
                    (g.source === "gog" || !g.installed ? qsTr("The folder %1 is deleted with everything in it.").arg(g.path) : qsTr("Its files in %1 are deleted.").arg(g.path))
                    + (g.installed && g.windows ? " " + qsTr("Its Windows folder stays, where most games keep their saves.") : "") + " " + qsTr("The game stays in your library."),
                    g.installed ? qsTr("Uninstall") : qsTr("Delete"), () => Library.stores.uninstall(id))
    }
    function setUpLauncher(source) {
        const name = Theme.sourceName(source)
        confirm.icon = Theme.sourceIcon(source)
        confirm.accent = Theme.blue
        confirm.ask(qsTr("Set up %1?").arg(name),
                    qsTr("Its installer is downloaded from its maker and run with Proton, which can take several minutes. If a window opens, go through it, and sign in once %1 is open.").arg(name)
                    + " " + qsTr("Do you have it in Lutris, Heroic, Bottles or Steam already? Then choose “Look for games” under Library instead, and its games come along."),
                    qsTr("Set up"), () => Library.launchers.setUp(source))
    }
    function askRemoveLauncher(source) {
        const name = Theme.sourceName(source), own = Library.launchers.list[source].own
        confirm.icon = own ? Icons.trash : Icons.close
        confirm.accent = Theme.red
        confirm.ask(qsTr("Remove %1?").arg(name),
                    own ? qsTr("Its Windows folder is deleted, with every game installed in it and any saves that aren't in the cloud. Games you installed on another drive stay there.")
                        : qsTr("It and its games leave the library. Nothing is deleted: another program set it up, and it stays there."),
                    own ? qsTr("Delete everything") : qsTr("Remove"), () => Library.removeLauncher(source, own))
    }
    function openMenu(id, item, x, y) {
        const g = Library.get(id)
        const own = g.source === "own", store = g.source === "epic" || g.source === "gog", through = Theme.isLauncher(g.source)
        const emulator = g.emulated ? [{ text: qsTr("Emulator…"), icon: Icons.chip, action: "emulator" }] : []
        const job = Library.stores.jobs[id], idle = !g.state && !job
        menu.gameId = id
        menu.anchor = { item: item, x: x, y: y }
        menu.items = [
            { text: g.state ? qsTr("Playing now") : job ? qsTr("Stop") : !g.installed ? (!store ? qsTr("Install in %1").arg(Theme.sourceName(g.source)) : g.partial ? qsTr("Continue installing") : qsTr("Install…")) : g.kind === "tool" ? qsTr("Start") : qsTr("Play"), icon: job ? Icons.stop : g.installed ? Icons.play : Icons.download, action: job ? "stopJob" : "play", enabled: !g.state && (g.startable || !g.installed) },
            { text: g.favorite ? qsTr("Remove from favourites") : qsTr("Add to favourites"), icon: g.favorite ? Icons.star : Icons.starOutline, action: "favorite" },
            { text: qsTr("Collections…"), icon: Icons.collections, action: "collections" }
        ].concat(g.kind === "game" ? [{ text: qsTr("Backlog…"), icon: Theme.statusIcon(g.status), action: "backlog" }] : [], [
            { text: g.hidden ? qsTr("Stop hiding") : qsTr("Hide"), icon: g.hidden ? Icons.eye : Icons.eyeOff, action: "hide" },
            { text: qsTr("Open folder"), icon: Icons.folder, action: "folder", enabled: !!g.installed }
            , { text: qsTr("Artwork…"), icon: Icons.brush, action: "art" }
            , { text: qsTr("Move to…"), icon: Icons.move, action: "kinds" }
            , { text: qsTr("Shortcuts…"), icon: Icons.shortcut, action: "shortcuts" }
        ]).concat(Library.backups.covers(id) ? [{ text: qsTr("Save backups…"), icon: Icons.saveBackup, action: "backups" }] : [])
          .concat(g.kind !== "game" ? [] : [g.copies.length > 1 ? { text: qsTr("Copies…"), icon: Icons.copies, action: "copies" } : { text: qsTr("Merge with…"), icon: Icons.merge, action: "merge" }],
                 store ? (g.windows ? [{ text: qsTr("Proton and Windows…"), icon: Icons.proton, action: "windows" }] : []).concat([
                        { text: qsTr("Launch options…"), icon: Icons.console_, action: "options" }].concat(
                        Library.saves.state(id).supported && g.installed ? [{ text: qsTr("Cloud saves…"), icon: Icons.cloud, action: "saves" }] : [], [
                        { text: qsTr("Find the game…"), icon: Icons.search, action: "match" }]),
                        g.update ? [{ text: qsTr("Update"), icon: Icons.update, action: "update", enabled: idle }] : [],
                        g.installed ? [{ text: qsTr("Check files"), icon: Icons.wrench, action: "repair", enabled: idle }, { separator: true },
                                       { text: qsTr("Uninstall"), icon: Icons.trash, action: "uninstall", danger: true, enabled: idle }] : [],
                        g.partial ? [{ separator: true }, { text: qsTr("Delete the download"), icon: Icons.trash, action: "uninstall", danger: true, enabled: idle }] : [])
                     : g.launcher ? [
                        { text: qsTr("Proton and Windows…"), icon: Icons.proton, action: "windows" },
                        { text: qsTr("Launch options…"), icon: Icons.console_, action: "options" }, { separator: true },
                        { text: qsTr("Remove"), icon: Icons.trash, action: "removeLauncher", danger: true, enabled: !g.state }]
                     : through ? (g.windows ? [{ text: qsTr("Proton and Windows…"), icon: Icons.proton, action: "windows" }] : []).concat([
                        { text: qsTr("Open %1").arg(Theme.sourceName(g.source)), icon: Theme.sourceIcon(g.source), action: "openLauncher" },
                        { text: qsTr("Find the game…"), icon: Icons.search, action: "match" }])
                     : g.source === "rom" ? emulator.concat([
                        { text: qsTr("Launch options…"), icon: Icons.console_, action: "options" },
                        { text: qsTr("Find the game…"), icon: Icons.search, action: "match" }])
                     : own ? emulator.concat(g.windows ? [{ text: qsTr("Proton and Windows…"), icon: Icons.proton, action: "windows" }] : []).concat([
                        { text: qsTr("Find the game…"), icon: Icons.search, action: "match" },
                        { text: qsTr("Launch options…"), icon: Icons.console_, action: "options" },
                        { text: qsTr("Edit"), icon: Icons.pencil, action: "edit" }, { separator: true },
                        { text: qsTr("Remove from library"), icon: Icons.trash, action: "remove", danger: true, enabled: !g.state }])
                     : (g.kind === "game" ? [{ text: qsTr("Launch options…"), icon: Icons.console_, action: "options" }] : []).concat([{ text: qsTr("Show in Steam"), icon: Icons.steam, action: "steam" },
                        { text: qsTr("Steam properties"), icon: Icons.tune, action: "properties", enabled: !!g.installed }]))
        menu.openAt(item, x, y)
    }

    Shortcut { sequence: "F11"; onActivated: win.toggleFullscreen() }
    Shortcut { sequence: "Ctrl+1"; onActivated: win.go(0) }
    Shortcut { sequence: "Ctrl+2"; onActivated: win.go(1) }
    Shortcut { sequence: "Ctrl+3"; onActivated: win.go(2) }
    Shortcut { sequence: "Ctrl+4"; onActivated: win.go(3) }
    Shortcut { sequence: "Ctrl+5"; onActivated: win.go(4) }
    Shortcut { sequence: "Ctrl+6"; onActivated: win.go(5) }
    Shortcut { sequence: "Ctrl+7"; onActivated: win.go(6) }
    Shortcut { sequence: "Ctrl+,"; onActivated: win.go(7) }
    Shortcut { sequence: "Ctrl+Tab"; onActivated: win.go((win.page + 1) % 8) }
    Shortcut { sequence: "Ctrl+Shift+Tab"; onActivated: win.go((win.page + 7) % 8) }
    Shortcut { sequence: "Ctrl+F"; onActivated: { if (!win.inLibrary || gamePage.shown) win.go(0); library.focusSearch() } }
    Shortcut { sequence: "Ctrl+D"; onActivated: if (gamePage.shown) gamePage.toggleFavorite(); else if (win.inLibrary) library.toggleFavorite() }
    Shortcut { sequence: "Ctrl+N"; onActivated: gameDialog.edit("") }
    Shortcut { sequence: "Ctrl+R"; onActivated: Library.rescan() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: Qt.exit(0) }
    Shortcut { sequence: "Ctrl+W"; autoRepeat: false; onActivated: closeSoon.start() }
    // A window that's gone before the key is let go would take it for held down when it's back
    Timer { id: closeSoon; interval: 250; onTriggered: win.close() }

    FocusScope {
        id: root
        anchors.fill: parent
        focus: true

        // Whatever a control doesn't use itself ends up here
        Keys.onPressed: event => {
            event.accepted = true
            if (event.key === Qt.Key_F14) { if (win.inLibrary) library.focusSearch(); else win.go(0) }
            else if (event.key === Qt.Key_F15) win.go((win.page + 7) % 8)
            else if (event.key === Qt.Key_F16) win.go((win.page + 1) % 8)
            else if (event.key === Qt.Key_Escape) {
                if (win.inLibrary && library.back()) return
                if (win.collection !== "") win.leaveCollection()
                else if (!win.inLibrary) win.go(0)
                else library.focusGrid()
            } else if (event.text.length === 1 && event.text > " " && event.text !== "\x7f" && win.inLibrary
                       && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)))
                library.startTyping(event.text) // just start typing to search
            else event.accepted = win.moveFocus(event.key)
        }

        Item {
            anchors.fill: parent
            visible: gamePage.opacity < 1
            NavRail {
                id: rail
                anchors { left: parent.left; top: parent.top; bottom: parent.bottom }
                items: win.pageInfo
                downloads: Library.stores.queue.length + Object.keys(Proton.jobs).length
                current: win.page
                onPicked: i => win.go(i)
            }
            LibraryPage {
                id: library
                anchors { left: rail.right; right: parent.right; top: parent.top; bottom: parent.bottom }
                visible: win.inLibrary
                title: win.pageInfo[win.page].label
                view: ["all", "installed", "favorites"][win.page] ?? "all"
                collection: win.collection
                onLeaveCollection: win.leaveCollection()
                onFillCollection: pickGames.fill(win.collection)
                onCollectionMenu: (item, x, y) => win.collectionMenu(win.collection, item, x, y)
                onOpenGame: id => gamePage.show(id)
                onGameMenu: (id, item, x, y) => win.openMenu(id, item, x, y)
                onAddGame: item => addMenu.openAt(item, item.width - addMenu.width, item.height + 8)
            }
            CollectionsPage {
                id: collections
                anchors { left: rail.right; right: parent.right; top: parent.top; bottom: parent.bottom }
                visible: win.page === 3 && win.collection === ""
                onOpenCollection: id => win.openCollection(id)
                onCollectionMenu: (id, item, x, y) => win.collectionMenu(id, item, x, y)
                onNewCollection: collectionDialog.begin("")
                onSurprise: surpriseDialog.begin()
            }
            SettingsPage {
                id: settings
                anchors { left: rail.right; right: parent.right; top: parent.top; bottom: parent.bottom }
                visible: win.page === 7
                onSetUpPad: padSetup.begin()
                onFindInstalled: importDialog.ask()
                picker: files
                onAddFolders: consoleFolders.ask()
                onFailed: m => snackbar.show(m)
                onSignIn: store => signIn.begin(store)
                onSetUpLauncher: source => win.setUpLauncher(source)
                onListGames: source => ownedDialog.begin(source)
                onRemoveLauncher: source => win.askRemoveLauncher(source)
            }
            DownloadsPage {
                id: downloads
                anchors { left: rail.right; right: parent.right; top: parent.top; bottom: parent.bottom }
                visible: win.page === 4
                onOpenGame: id => { win.page = 0; gamePage.show(id) }
                onDiscard: id => win.askUninstall(id)
            }
            StatsPage {
                id: stats
                anchors { left: rail.right; right: parent.right; top: parent.top; bottom: parent.bottom }
                visible: win.page === 5
                onOpenGame: id => { win.page = 0; gamePage.show(id) }
            }
            ProtonPage {
                id: proton
                anchors { left: rail.right; right: parent.right; top: parent.top; bottom: parent.bottom }
                visible: win.page === 6
                onRemoveBuild: build => {
                    const uses = Library.usesOf(build.path)
                    confirm.icon = Icons.trash
                    confirm.accent = Theme.red
                    confirm.ask(qsTr("Remove %1?").arg(build.name),
                                uses ? qsTr("Games that use it (%1) go back to the default version.").arg(uses) : qsTr("You can download it again at any time."),
                                qsTr("Remove"), () => {
                                    Library.dropProton(build.path)
                                    if (Settings.defaultProton === build.path) Settings.defaultProton = ""
                                    Proton.remove(build.path)
                                })
                }
            }
        }

        GamePage {
            id: gamePage
            anchors.fill: parent
            onClosed: id => { library.select(id); library.focusGrid() }
            onPlay: id => win.play(id)
            onMatch: id => matchDialog.ask(id)
            onScreenshots: (list, i) => viewer.show(list, i)
            onMenu: (id, item, x, y) => win.openMenu(id, item, x, y)
            onStatusMenu: (id, item, x, y) => win.openStatus(id, item, x, y)
        }

        // What the controller's buttons do here
        Rectangle {
            anchors { right: parent.right; bottom: parent.bottom; margins: Theme.edge }
            width: hints.implicitWidth + 32
            height: 46
            radius: 23
            color: Theme.surfaceHigh
            border { width: 1; color: Theme.outline }
            visible: opacity > 0
            opacity: Input.device === "gamepad" ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.medium } }
            Row {
                id: hints
                anchors.centerIn: parent
                spacing: 18
                PadHint { button: "confirm"; text: qsTr("Choose") }
                PadHint { button: "back"; text: qsTr("Back") }
                PadHint { visible: win.inLibrary; button: "x"; text: qsTr("Favourite") }
                PadHint { visible: win.inLibrary && !gamePage.shown; button: "y"; text: qsTr("Search") }
                PadHint { visible: win.inLibrary; button: "menu"; text: qsTr("Menu") }
                PadHint { visible: !gamePage.shown; button: "shoulders"; text: qsTr("Page") }
            }
        }
    }

    ContextMenu {
        id: menu
        property string gameId
        property var anchor
        width: 260
        onTriggered: action => {
            const id = gameId, g = Library.get(id)
            switch (action) {
            case "play": win.play(id); break
            case "stopJob": Library.stores.cancel(id); break
            case "update": Library.stores.update(id); break
            case "repair": Library.stores.repair(id); break
            case "options": optionsDialog.edit(id); break
            case "saves": savesDialog.show(id); break
            case "backups": backupsDialog.show(id); break
            case "shortcuts": {
                const now = Library.shortcuts.state(id)
                submenu.items = [{ header: qsTr("Start it from") },
                    { text: qsTr("The app menu"), icon: now.menu ? Icons.check : "", action: "shortcut:menu" }, { text: qsTr("The desktop"), icon: now.desktop ? Icons.check : "", action: "shortcut:desktop" }]
                submenu.openAt(anchor.item, anchor.x, anchor.y)
                break
            }
            case "uninstall":
                win.askUninstall(id)
                break
            case "favorite": Library.setFavorite(id, !g.favorite); break
            case "hide":
                Library.setHidden(id, !g.hidden)
                if (!g.hidden) { gamePage.gameId = ""; snackbar.show(qsTr("%1 is hidden. Settings can show hidden games.").arg(g.name)); library.focusGrid() }
                break
            case "folder": Library.openFolder(id); break
            case "steam": Qt.openUrlExternally("steam://nav/games/details/" + g.sourceId); break
            // Where Steam keeps a game's Proton version and launch options
            case "properties": Qt.openUrlExternally("steam://gameproperties/" + g.sourceId); break
            case "kinds":
                submenu.items = [["game", qsTr("Games"), Icons.controller], ["soundtrack", qsTr("Soundtracks"), Icons.music], ["tool", qsTr("Tools"), Icons.tools]]
                    .map(k => ({ text: k[1], icon: k[2], action: "kind:" + k[0], enabled: g.kind !== k[0] }))
                submenu.openAt(anchor.item, anchor.x, anchor.y)
                break
            case "windows":
                submenu.items = [{ header: qsTr("Proton version") }]
                    .concat([{ label: qsTr("Default (%1)").arg(Proton.nameOf(Settings.defaultProton)), value: "" }, { label: Proton.nameOf("GE-Proton"), value: "GE-Proton" }]
                        .concat(Proton.installed.map(b => ({ label: b.name, value: b.path })))
                        .map(o => ({ text: o.label, icon: g.proton === o.value ? Icons.check : "", action: "proton:" + o.value })))
                    .concat([{ separator: true }, { header: qsTr("Windows") },
                        { text: qsTr("Run a program…"), icon: Icons.play, action: "run" },
                        { text: qsTr("Install components…"), icon: Icons.box, action: "components" },
                        { text: qsTr("Wine settings"), icon: Icons.cog, action: "winecfg" },
                        { text: qsTr("Open the C: drive"), icon: Icons.folder, action: "prefix" }])
                submenu.openAt(anchor.item, anchor.x, anchor.y)
                break
            case "emulator": {
                const all = Library.emulators.choices(g.platform), usual = all.find(e => e.id === Library.emulators.choice(g.platform))
                submenu.items = [{ header: qsTr("Runs with") }].concat(all.length === 0 ? [{ text: qsTr("No emulator found"), enabled: false }]
                    : [{ text: qsTr("Default (%1)").arg(usual.name), icon: all.some(e => e.id === g.proton) ? "" : Icons.check, action: "proton:" }]
                        .concat(all.map(e => ({ text: e.name, icon: g.proton === e.id ? Icons.check : "", action: "proton:" + e.id })))
                        .concat([{ separator: true }, { text: qsTr("Open %1 for its settings").arg((all.find(e => e.id === g.proton) ?? usual).name.split(",")[0]), icon: Icons.open,
                                   action: "openEmulator:" + (all.find(e => e.id === g.proton) ?? usual).id }]))
                submenu.openAt(anchor.item, anchor.x, anchor.y)
                break
            }
            case "art": artDialog.choose(id); break
            case "backlog": win.openStatus(id, anchor.item, anchor.x, anchor.y); break
            case "collections":
                submenu.items = [{ text: qsTr("New collection…"), icon: Icons.plus, action: "newCollection" }]
                    .concat(Library.collections.list.some(c => !c.auto) ? [{ separator: true }] : [],
                        Library.collections.list.filter(c => !c.auto).map(c => ({ text: c.name, icon: Library.collections.has(c.id, id) ? Icons.check : "", action: "collection:" + c.id })))
                submenu.openAt(anchor.item, anchor.x, anchor.y)
                break
            case "copies":
                submenu.items = [{ header: qsTr("Which one to play") }, { text: qsTr("Automatic, installed ones first"), icon: g.copies.some(c => c.preferred) ? "" : Icons.check, action: "prefer:" }]
                    .concat(g.copies.map(c => ({ text: Theme.sourceName(c.source) + (c.installed ? qsTr(", installed") : ""), icon: c.preferred ? Icons.check : "", action: "prefer:" + c.id })),
                        [{ separator: true }, { text: qsTr("Merge with another…"), icon: Icons.merge, action: "merge" }, { text: qsTr("Show each on its own"), icon: Icons.split, action: "separate" }])
                submenu.openAt(anchor.item, anchor.x, anchor.y)
                break
            case "merge": pickGames.mergeFor(id); break
            case "match": matchDialog.ask(id); break
            case "edit": gameDialog.edit(id); break
            case "openLauncher": Library.play(g.source + ":launcher"); break
            case "removeLauncher": win.askRemoveLauncher(g.source); break
            case "remove":
                confirm.icon = Icons.trash
                confirm.accent = Theme.red
                confirm.ask(qsTr("Remove %1?").arg(g.name), qsTr("It leaves the library and its playtime is forgotten. The game's files stay where they are."),
                            qsTr("Remove"), () => Library.removeOwn(id))
                break
            }
        }
    }
    ContextMenu {
        id: submenu
        width: 320
        onTriggered: action => {
            const id = menu.gameId
            if (action.startsWith("status:")) {
                Library.setStatus(id, action.slice(7))
                if (!gamePage.shown) library.focusGrid()
            } else if (action.startsWith("kind:")) {
                Library.setKind(id, action.slice(5))
                if (!gamePage.shown) library.focusGrid()
            } else if (action.startsWith("collection:")) {
                const c = action.slice(11), had = Library.collections.has(c, id), name = Library.collections.list.find(l => l.id === c).name
                Library.collections.put(c, [id], !had)
                snackbar.show((had ? qsTr("Taken out of %1") : qsTr("Added to %1")).arg(name))
                if (!gamePage.shown) library.focusGrid()
            } else if (action === "newCollection") collectionDialog.begin(id)
            else if (action === "merge") pickGames.mergeFor(id)
            else if (action === "separate" || action.startsWith("prefer:")) {
                if (action === "separate") Library.separate(id); else Library.prefer(id, action.slice(7))
                if (gamePage.shown) gamePage.gameId = Library.leadOf(id); else { library.select(id); library.focusGrid() }
            } else if (action.startsWith("shortcut:")) {
                const where = action.slice(9)
                Library.shortcuts.set(menu.gameId, where, !Library.shortcuts.state(menu.gameId)[where])
            } else if (action.startsWith("openEmulator:")) {
                const e = Library.emulators.open(action.slice(13))
                if (e) snackbar.show(e)
            } else if (action.startsWith("proton:")) Library.setProton(id, action.slice(7))
            else if (action === "run") files.pick(qsTr("Choose a program to run"), [], Library.get(id).path, p => Library.runInPrefix(id, p))
            else if (action === "components") components.ask(id)
            else if (action === "winecfg") Library.runInPrefix(id, "winecfg")
            else if (action === "prefix") Library.openPrefix(id)
        }
    }
    ContextMenu {
        id: groupMenu
        property string collectionId
        onTriggered: action => {
            const id = collectionId
            if (action === "fill") pickGames.fill(id)
            else if (action === "edit") collectionDialog.edit(id)
            else if (action === "earlier" || action === "later") { collections.currentId = id; Library.collections.move(id, action === "later" ? 1 : -1); if (win.collection === "") collections.focusCurrent() }
            else {
                confirm.icon = Icons.trash
                confirm.accent = Theme.red
                confirm.ask(qsTr("Delete %1?").arg(Library.collections.list.find(c => c.id === id).name), qsTr("Only the collection goes. The games in it stay in your library."), qsTr("Delete"), () => {
                    Library.collections.remove(id)
                    win.go(3)
                })
            }
        }
    }
    CollectionDialog {
        id: collectionDialog
        // One made on its page opens; one made from a game's menu only gets the game
        onMade: id => { if (game === "") { win.openCollection(id); if (!auto) pickGames.fill(id) } else snackbar.show(qsTr("Added to %1").arg(Library.collections.list.find(c => c.id === id).name)) }
    }
    PickGamesDialog { id: pickGames; onMerged: id => { if (gamePage.shown) gamePage.gameId = Library.leadOf(id); else { library.select(id); library.focusGrid() } } }
    ComponentsDialog { id: components }
    ArtDialog { id: artDialog; picker: files; onChooseGame: id => gridGames.ask(id) }
    GridGameDialog { id: gridGames; onChosen: artDialog.reload() }
    SignInDialog { id: signIn }
    InstallDialog { id: installDialog; picker: files }
    ImportDialog { id: importDialog; picker: files }
    ConsoleFoldersDialog { id: consoleFolders; picker: files; onAdded: n => snackbar.show(n === 1 ? qsTr("1 game is being added") : qsTr("%1 games are being added").arg(n)) }
    ContextMenu {
        id: addMenu
        width: 280
        items: [{ text: qsTr("A game's file…"), icon: Icons.controller, action: "file" },
                { text: qsTr("Folders for emulators…"), icon: Icons.handheld, action: "emulators" },
                { text: qsTr("From other launchers…"), icon: Icons.search, action: "launchers" }]
        onTriggered: a => a === "file" ? gameDialog.edit("") : a === "emulators" ? consoleFolders.ask() : importDialog.ask()
    }
    OwnedDialog { id: ownedDialog }
    OptionsDialog { id: optionsDialog; onCopied: snackbar.show(qsTr("Copied. Paste it in the game's properties in Steam.")) }
    SurpriseDialog { id: surpriseDialog; onChosen: id => gamePage.show(id) }
    SavesDialog { id: savesDialog }
    SavesQuestion { id: savesQuestion }
    BackupsDialog { id: backupsDialog; picker: files }
    Connections {
        target: Library.saves
        function onQuestionChanged() { if (Library.saves.question.id && !win.visible) win.present() }
    }
    MatchDialog { id: matchDialog }
    ScreenshotViewer { id: viewer }
    PadSetup { id: padSetup }
    ConfirmDialog { id: confirm }
    FilePicker { id: files }
    GameDialog { id: gameDialog; picker: files; 
        onSaved: (id, added) => {
            if (!added) return
            snackbar.show(qsTr("%1 is in your library").arg(Library.get(id).name))
            gamePage.show(id)
        }
    }
    OnScreenKeyboard { id: osk }

    Connections {
        target: Library
        // The first start has no games until the first scan is done
        function onScanningChanged() { if (Library.ready && !win.settled) { win.settled = true; if (win.inLibrary && !gamePage.shown && Input.device === "mouse") library.focusGrid() } }
        function onMessage(text) { snackbar.show(text) }
        function onFailed(text) { if (!win.visible) win.present(); snackbar.show(text, true) }
    }
    Connections {
        target: Proton
        function onMessage(text) { snackbar.show(text) }
        function onFailed(text) { snackbar.show(text, true) }
    }
    Snackbar { id: snackbar }
}
