import QtQuick
import QtQuick.Window
import QtQuick.Layouts

Window {
    id: win
    property bool wantFullscreen: false
    property bool wantCouch: false
    readonly property QtObject keyboard: QtObject { // used by TextEntry and NotePad
        readonly property bool opened: osk.item?.opened ?? false
        readonly property var field: osk.item?.field ?? null
        function openFor(entry) { osk.get().openFor(entry) }
    }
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
        { icon: Icons.pictures, label: qsTr("Screenshots"), page: 9 },
        { icon: Icons.deals, label: qsTr("Deals"), page: 10 },
        { icon: Icons.news, label: qsTr("News"), page: 11 },
        { icon: Icons.downloads, label: qsTr("Downloads"), page: 4 },
        { icon: Icons.chart, label: qsTr("Stats"), page: 5 },
        { icon: Icons.proton, label: qsTr("Proton"), page: 6 },
        { icon: Icons.storage, label: qsTr("Storage"), page: 7 },
        { icon: Icons.cog, label: qsTr("Settings"), page: 8, bottom: true }
    ]
    readonly property bool gameShown: gamePage.item?.shown ?? false
    // The page that's open, when it isn't the library
    function other() { return (page === 3 ? collections : page === 4 ? downloads : page === 5 ? (reviewing ? review : stats) : page === 6 ? proton : page === 7 ? storage : page === 9 ? captures : page === 10 ? deals : page === 11 ? news : settings).get() }
    property int page: 0
    property bool reviewing: false // the year in review, on the stats' page
    property bool settled: false
    property string collection: "" // the one that's open on its page
    readonly property bool inLibrary: page < 3 || collection !== ""
    // The pages as they are in the rail, round and round
    function beside(by) { const all = pageInfo.map(p => p.page); return all[(all.indexOf(page) + by + all.length) % all.length] }
    function go(i) {
        if (couch) return
        if (gameShown) gamePage.get().close()
        collection = ""
        reviewing = false
        page = i
        if (inLibrary) library.focusGrid()
        else { other().reset(); if (!(page === 3 && collections.get().focusCurrent() || page === 9 && captures.get().refocus() || page === 10 && deals.get().refocus() || page === 11 && news.get().refocus()) && !Nav.first(other())) rail.focusCurrent() }
    }
    function openReview(on) { reviewing = on; other().reset(); if (!Nav.first(other())) rail.focusCurrent() }
    function openShot(shot, item) { shotMenu.shot = shot; shotMenu.openAt(item, Math.max(0, item.width - shotMenu.width - 8), Math.min(item.height, 48)) }
    // The capture button, for games Steam doesn't do it for
    function takeScreenshot() { Library.captures.take() }
    readonly property string onNow: Library.playing(Library.revision)
    Binding { target: Input; property: "alert"; value: win.onNow !== "" && (Settings.padCapture || win.overlaid || Settings.replay) }
    Connections {
        target: Input
        function onReplayAsked() { win.saveReplay() }
        function onCaptureAsked() { if (win.onNow !== "" && Settings.padCapture && Library.get(win.onNow).source !== "steam") win.takeScreenshot() }
    }
    Connections { target: Library.captures; function onTaken() { Input.rumble() } }
    // What can be done about the space a game takes
    function openSpace(id, item) {
        const g = Library.get(id), store = Theme.isStore(g.source), busy = !!g.state || !!Library.stores.jobs[id]
        spaceMenu.gameId = id
        spaceMenu.items = [{ text: qsTr("Open its page"), icon: Icons.controller, action: "page" }, { text: qsTr("Open folder"), icon: Icons.folder, action: "folder" }].concat(
            Library.storage.moving[id] ? [{ text: qsTr("Stop moving"), icon: Icons.stop, action: "stop" }]
            : store && g.installed ? [{ text: qsTr("Move to another folder…"), icon: Icons.move, action: "move", enabled: !busy }] : [],
            store && g.installed ? [{ separator: true }, { text: qsTr("Uninstall"), icon: Icons.trash, action: "uninstall", danger: true, enabled: !busy && !Library.storage.moving[id] }]
            : g.source === "steam" ? [{ separator: true }, { text: qsTr("Uninstall in Steam"), icon: Icons.trash, action: "steam", danger: true, enabled: !busy }] : [])
        spaceMenu.openAt(item, Math.max(0, item.width - spaceMenu.width - 20), 52)
    }
    function askClean(paths, size, saves, title) {
        confirm.icon = Icons.trash
        confirm.accent = saves ? Theme.red : Theme.orange
        confirm.ask(title !== "" ? qsTr("Put the leftovers of %1 in the trash?").arg(title) : qsTr("Put these %1 in the trash?").arg(paths.length),
                    (saves ? qsTr("Saves and settings of the game may be in it that aren't in any cloud. Look into it first if you ever want to play it again.") + " " : "")
                    + qsTr("%1 come free once you empty the trash.").arg(size),
                    qsTr("Put in the trash"), () => Library.storage.trash(paths))
    }
    function openStatus(id, item, x, y) {
        const now = Library.get(id).status
        menu.gameId = id
        submenu.items = Theme.statuses.map(s => ({ text: Theme.statusName(s) + (s === now ? "  ✓" : ""), icon: Theme.statusIcon(s), action: "status:" + s }))
            .concat(now ? [{ separator: true }, { text: qsTr("Take out of the backlog"), icon: Icons.close, action: "status:" }] : [])
        submenu.openAt(item, x, y)
    }
    function openCollection(id) { if (couch) { couchLoader.item.openCollection(id); return } collection = id; library.currentId = ""; library.toTop(); library.focusGrid() }
    function leaveCollection() { collections.get().currentId = collection; collection = ""; if (!collections.get().focusCurrent() && !Nav.first(collections.get())) rail.focusCurrent() }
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
    // What had the focus is gone: whatever is closest to it on the page that's shown
    Connections {
        target: Nav
        function onLost() {
            if (win.couch) couchLoader.item?.refocus()
            else if (gameShown) Nav.closest(gamePage.get())
            else if (!Nav.closest(win.inLibrary ? library : win.other())) root.forceActiveFocus()
        }
    }
    function moveFocus(key) {
        if (key === Qt.Key_Left || key === Qt.Key_Right) return Nav.move(root, key)
        const here = rail.activeFocus ? rail : inLibrary ? library : other()
        if (Nav.move(here, key)) return true
        if (!inLibrary && !rail.activeFocus && key === Qt.Key_Down) here.toEnd()
        return false
    }
    // Back from the tray, or in front of other windows. One that's open somewhere else is closed for a
    // moment, which brings it to the workspace that's being looked at.
    property bool wasFullscreen: false
    function present() {
        onlyGame = false
        aside = false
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
            onGo: page => { win.couch = false; win.present(); win.go(page) }
            onPlay: id => win.play(id)
            onCouch: win.showCouch()
        }
    }
    function toggleFullscreen() { visibility = visibility === Window.FullScreen ? Window.Windowed : Window.FullScreen }

    // Couch mode: the whole screen, for a controller. The window goes back to how it was after it.
    property bool couch: false
    property int beforeCouch: Window.Windowed
    readonly property string playingNow: couch ? Library.playing(Library.revision) : ""
    function showCouch() { couch = true; present() }
    onCouchChanged: {
        aside = false
        if (couch) {
            if (gameShown) gamePage.get().gameId = ""
            beforeCouch = visibility === Window.FullScreen ? Window.FullScreen : Window.Windowed
            if (visible && !playingNow) visibility = Window.FullScreen
            wasFullscreen = true
        } else {
            if (visible) visibility = beforeCouch
            wasFullscreen = beforeCouch === Window.FullScreen
            go(page < 3 ? page : 0)
        }
    }
    // Couch mode stays in front, with the game's artwork, until the game has a window. Then it hides:
    // Hyprland would keep that window behind one in full screen. It's back when the game closes.
    property bool aside: false
    property bool gameSeen: false
    function stepAside() {
        gameSeen = true
        if (!couch || !visible || !playingNow) return
        aside = true
        hideWindow()
    }
    function comeBack() {
        if (!couch || !(visible || aside)) return
        aside = false
        showFullScreen()
        raise()
        requestActivate()
    }
    WindowWatch {
        id: gameWindow
        watching: win.playingNow !== ""
        onAppeared: win.stepAside()
        onGone: played => { if (!played) win.gameSeen = false; win.comeBack() }
    }
    // Installing a game that isn't Pelihalli's to install: the store's window would be behind couch
    // mode too. It stays on the game's page until there is one, and is back when that's closed.
    WindowWatch {
        id: askWindow
        property bool seen: false
        function begin() { end(); watching = true; giveUp.restart() }
        function end() { seen = false; watching = false; giveUp.stop() }
        onAppeared: { seen = true; if (win.couch && win.visible && !win.playingNow) { win.aside = true; win.hideWindow() } }
        onGone: { end(); if (!win.playingNow) win.comeBack() }
    }
    Timer { id: giveUp; interval: 60000; onTriggered: if (!askWindow.seen) askWindow.end() }
    onPlayingNowChanged: {
        gameSeen = false
        if (playingNow) askWindow.end()
        if (couch && !playingNow) backSoon.start()
    }
    Timer { id: backSoon; interval: 300; onTriggered: if (!win.playingNow) win.comeBack() }
    onActiveChanged: if (!active && playingNow) gameSeen = true
    // Where nobody tells about windows, one that opened on top has taken the focus. If nothing has
    // after a while, it may be behind.
    Timer {
        interval: 10000
        running: win.couch && win.visible && win.active && !gameWindow.works && !win.gameSeen && Library.get(win.playingNow, Library.revision).state === "running"
        onTriggered: win.visibility = Window.Windowed
    }
    Binding { target: Theme; property: "zoom"; value: win.couch ? Theme.couchZoom : 1 }
    Binding { target: Theme; property: "couchZoom"; when: win.couch; restoreMode: Binding.RestoreNone; value: Math.max(0.6, win.height / 1000) * Settings.couchSize }
    Power { id: power }

    // Colours: Tokyo Night or from the wallpaper on this window's screen (same engine as Kansio and Kuva)
    Binding { target: Theme; property: "pal"; value: ColorScheme.colors }
    Binding { target: Library; property: "merging"; value: Settings.mergeCopies }
    Binding { target: ColorScheme; property: "mode"; value: Settings.colorMode }
    Binding { target: ColorScheme; property: "screenName"; value: win.screen ? win.screen.name : "" }
    Component.onCompleted: {
        Nav.watch(win)
        ColorScheme.refresh()
        if (Library.archive.restored) snackbar.show(qsTr("Pelihalli is back to how it was %1").arg(Theme.moment(Library.archive.restored)))
        if (firstGame !== "") {
            wasFullscreen = Settings.startFullscreen
            onlyGame = true
            Qt.callLater(() => playNamed(firstGame))
        } else if (wantCouch || Settings.startCouch) {
            couch = true
        } else if (wantFullscreen || Settings.startFullscreen) {
            visibility = Window.FullScreen
        }
        library.focusGrid()
    }

    function play(id) {
        const g = Library.get(id)
        if (!g.installed && Theme.isStore(g.source)) {
            present()
            if (g.partial) Library.stores.resume(id)
            else installDialog.get().ask(id)
            return
        }
        // Steam and the launchers ask in a window of their own
        const installing = !g.installed && g.kind === "game"
        if (installing && couch && visible) { askWindow.quick = g.source === "steam"; askWindow.begin() }
        const problem = Library.play(id)
        if (problem) askWindow.end()
        if (problem) present() // it may have been started from the tray
        else if (couch && visible && g.kind === "game" && !installing) couchLoader.item.launched()
        if (problem !== "notExecutable") return
        confirm.icon = Icons.shield
        confirm.accent = Theme.yellow
        confirm.ask(qsTr("Allow this file to run?"),
                    qsTr("%1 isn't marked as a program, which is normal for downloaded files. Only allow it if you trust where it came from.").arg(Library.get(id).path),
                    qsTr("Allow and play"), () => { if (Library.makeExecutable(id)) Library.play(id) })
    }
    // Settings are a page in the window and another in couch mode
    function connectSettings(page) {
        page.setUpPad.connect(() => padSetup.get().begin())
        page.findInstalled.connect(() => importDialog.get().ask())
        page.addFolders.connect(() => consoleFolders.get().ask())
        page.failed.connect(m => snackbar.show(m))
        page.signIn.connect(store => signIn.get().begin(store))
        page.setUpLauncher.connect(source => setUpLauncher(source))
        page.listGames.connect(source => ownedDialog.get().begin(source))
        page.removeLauncher.connect(source => askRemoveLauncher(source))
    }
    function connectDeals(page) {
        page.freeMenu.connect((offer, item) => dealMenu.free(offer, item))
        page.wishMenu.connect((wish, item) => dealMenu.wished(wish, item))
        page.openBundle.connect(b => bundleDialog.get().show(b))
        page.addMenu.connect(item => dealMenu.add(item))
        page.settings.connect(() => { if (couch) couchLoader.item.openPage("settings"); else { go(8); settings.get().toDeals() } })
    }
    function askRemoveBuild(build) {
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
    function askUninstall(id) {
        const g = Library.get(id)
        confirm.icon = Icons.trash
        confirm.accent = Theme.red
        confirm.ask(g.installed ? qsTr("Uninstall %1?").arg(g.name) : qsTr("Delete the download of %1?").arg(g.name),
                    (g.source !== "epic" || !g.installed ? qsTr("The folder %1 is deleted with everything in it.").arg(g.path) : qsTr("Its files in %1 are deleted.").arg(g.path))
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
        const own = g.source === "own", store = Theme.isStore(g.source), through = Theme.isLauncher(g.source)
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
        ]).concat(Library.mods.covers(id) ? [{ text: qsTr("Mods…"), icon: Icons.puzzle, action: "mods" }] : [])
          .concat(g.kind === "game" && !g.launcher ? [{ text: qsTr("Controller layout…"), icon: Icons.controller, action: "layout" }] : [])
          .concat(Library.backups.covers(id) ? [{ text: qsTr("Save backups…"), icon: Icons.saveBackup, action: "backups" }] : [])
          .concat(g.kind !== "game" ? [] : [g.copies.length > 1 ? { text: g.versions ? qsTr("Versions…") : qsTr("Copies…"), icon: Icons.copies, action: "copies" } : { text: qsTr("Merge with…"), icon: Icons.merge, action: "merge" }],
                 store ? (g.windows ? [{ text: qsTr("Proton and Windows…"), icon: Icons.proton, action: "windows" }] : []).concat([
                        { text: qsTr("Launch options…"), icon: Icons.console_, action: "options" }].concat(
                        Library.saves.state(id).supported && g.installed ? [{ text: qsTr("Cloud saves…"), icon: Icons.cloud, action: "saves" }] : [], [
                        { text: qsTr("Find the game…"), icon: Icons.search, action: "match" }]),
                        g.update ? [{ text: qsTr("Update"), icon: Icons.update, action: "update", enabled: idle }] : [],
                        g.installed ? [{ text: Theme.isDirect(g.source) ? qsTr("Download again") : qsTr("Check files"), icon: Icons.wrench, action: "repair", enabled: idle }, { separator: true },
                                       { text: qsTr("Uninstall"), icon: Icons.trash, action: "uninstall", danger: true, enabled: idle }] : [],
                        g.partial ? [{ separator: true }, { text: qsTr("Delete the download"), icon: Icons.trash, action: "uninstall", danger: true, enabled: idle }] : [])
                     : g.launcher ? [
                        { text: qsTr("Proton and Windows…"), icon: Icons.proton, action: "windows" },
                        { text: qsTr("Launch options…"), icon: Icons.console_, action: "options" }, { separator: true },
                        { text: qsTr("Remove"), icon: Icons.trash, action: "removeLauncher", danger: true, enabled: !g.state }]
                     : through ? (g.windows ? [{ text: qsTr("Proton and Windows…"), icon: Icons.proton, action: "windows" }] : []).concat([
                        { text: qsTr("Open %1").arg(Theme.sourceName(g.source)), icon: Theme.sourceIcon(g.source), action: "openLauncher" },
                        { text: qsTr("Find the game…"), icon: Icons.search, action: "match" }])
                     : g.source === "minecraft" ? [
                        { text: qsTr("Mods, worlds and settings…"), icon: Icons.tune, action: "instance" },
                        { text: qsTr("Launch options…"), icon: Icons.console_, action: "options" }]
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

    Shortcut { sequence: "F11"; onActivated: if (win.couch) win.couch = false; else win.toggleFullscreen() }
    Shortcut { sequences: ["F10", "F17"]; onActivated: win.couch = !win.couch }
    Shortcut { sequence: "Ctrl+1"; onActivated: win.go(0) }
    Shortcut { sequence: "Ctrl+2"; onActivated: win.go(1) }
    Shortcut { sequence: "Ctrl+3"; onActivated: win.go(2) }
    Shortcut { sequence: "Ctrl+4"; onActivated: win.go(3) }
    Shortcut { sequence: "Ctrl+5"; onActivated: win.go(4) }
    Shortcut { sequence: "Ctrl+6"; onActivated: win.go(5) }
    Shortcut { sequence: "Ctrl+7"; onActivated: win.go(6) }
    Shortcut { sequence: "Ctrl+8"; onActivated: win.go(7) }
    Shortcut { sequence: "Ctrl+9"; onActivated: win.go(9) }
    Shortcut { sequence: "Ctrl+,"; onActivated: win.go(8) }
    Shortcut { sequence: "Ctrl+Tab"; onActivated: win.go(win.beside(1)) }
    Shortcut { sequence: "Ctrl+Shift+Tab"; onActivated: win.go(win.beside(-1)) }
    Shortcut { sequence: "Ctrl+F"; onActivated: { if (!win.inLibrary || gameShown) win.go(0); library.focusSearch() } }
    Shortcut { sequence: "Ctrl+D"; onActivated: if (gameShown) gamePage.get().toggleFavorite(); else if (win.inLibrary) library.toggleFavorite() }
    Shortcut { sequence: "Ctrl+N"; onActivated: gameDialog.get().edit("") }
    Shortcut { sequence: "Ctrl+R"; onActivated: Library.rescan() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: Qt.exit(0) }
    Shortcut { sequence: "Ctrl+W"; autoRepeat: false; onActivated: closeSoon.start() }
    // A window that's gone before the key is let go would take it for held down when it's back
    Timer { id: closeSoon; interval: 250; onTriggered: win.close() }

    FocusScope {
        id: root
        anchors.fill: parent
        focus: !win.couch
        enabled: !win.couch
        visible: !win.couch

        // Whatever a control doesn't use itself ends up here
        Keys.onPressed: event => {
            event.accepted = true
            if (event.key === Qt.Key_F14) { if (win.inLibrary) library.focusSearch(); else win.go(0) }
            else if (event.key === Qt.Key_F15) win.go(win.beside(-1))
            else if (event.key === Qt.Key_F16) win.go(win.beside(1))
            else if (event.key === Qt.Key_Escape) {
                if (win.inLibrary && library.back()) return
                if (win.collection !== "") win.leaveCollection()
                else if (win.page === 5 && win.reviewing) win.openReview(false)
                else if (!win.inLibrary) win.go(0)
                else library.focusGrid()
            } else if (event.text.length === 1 && event.text > " " && event.text !== "\x7f" && win.inLibrary
                       && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)))
                library.startTyping(event.text) // just start typing to search
            else event.accepted = win.moveFocus(event.key)
        }

        Item {
            id: pages
            anchors.fill: parent
            visible: (gamePage.item?.opacity ?? 0) < 1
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
                onFillCollection: pickGames.get().fill(win.collection)
                onCollectionMenu: (item, x, y) => win.collectionMenu(win.collection, item, x, y)
                onCouch: win.couch = true
                onOpenGame: id => gamePage.get().show(id)
                onGameMenu: (id, item, x, y) => win.openMenu(id, item, x, y)
                onAddGame: item => addMenu.openAt(item, item.width - addMenu.width, item.height + 8)
            }
            Later {
                id: collections
                into: pages
                CollectionsPage {
                    anchors { left: rail.right; right: parent.right; top: parent.top; bottom: parent.bottom }
                    visible: win.page === 3 && win.collection === ""
                    onOpenCollection: id => win.openCollection(id)
                    onCollectionMenu: (id, item, x, y) => win.collectionMenu(id, item, x, y)
                    onNewCollection: collectionDialog.get().begin("")
                    onSurprise: surpriseDialog.get().begin()
                }
            }
            Later {
                id: settings
                into: pages
                SettingsPage {
                    anchors { left: rail.right; right: parent.right; top: parent.top; bottom: parent.bottom }
                    visible: win.page === 8
                    picker: filePicker
                    Component.onCompleted: win.connectSettings(this)
                }
            }
            Later {
                id: downloads
                into: pages
                DownloadsPage {
                    anchors { left: rail.right; right: parent.right; top: parent.top; bottom: parent.bottom }
                    visible: win.page === 4
                    onOpenGame: id => { win.page = 0; gamePage.get().show(id) }
                    onDiscard: id => win.askUninstall(id)
                }
            }
            Later {
                id: stats
                into: pages
                StatsPage {
                    anchors { left: rail.right; right: parent.right; top: parent.top; bottom: parent.bottom }
                    visible: win.page === 5 && !win.reviewing
                    onOpenGame: id => { win.page = 0; gamePage.get().show(id) }
                    onReview: win.openReview(true)
                }
            }
            Later {
                id: review
                into: pages
                YearPage {
                    anchors { left: rail.right; right: parent.right; top: parent.top; bottom: parent.bottom }
                    visible: win.page === 5 && win.reviewing
                    onOpenGame: id => { win.page = 0; win.reviewing = false; gamePage.get().show(id) }
                    onLeave: win.openReview(false)
                    onPicture: data => yearPicture.get().show(data)
                }
            }
            Later {
                id: captures
                into: pages
                CapturesPage {
                    anchors { left: rail.right; right: parent.right; top: parent.top; bottom: parent.bottom }
                    visible: win.page === 9
                    onShow: (list, i) => viewer.get().show(list, i)
                    onShotMenu: (shot, item) => win.openShot(shot, item)
                }
            }
            Later {
                id: deals
                into: pages
                DealsPage {
                    anchors { left: rail.right; right: parent.right; top: parent.top; bottom: parent.bottom }
                    visible: win.page === 10
                    Component.onCompleted: win.connectDeals(this)
                }
            }
            Later {
                id: news
                into: pages
                NewsPage {
                    anchors { left: rail.right; right: parent.right; top: parent.top; bottom: parent.bottom }
                    visible: win.page === 11
                    onOpenPost: (id, key) => newsDialog.get().show(id, key)
                    onOpenGame: id => { win.page = 0; gamePage.get().show(id) }
                }
            }
            Later {
                id: storage
                into: pages
                StoragePage {
                    anchors { left: rail.right; right: parent.right; top: parent.top; bottom: parent.bottom }
                    visible: win.page === 7
                    onGameMenu: (id, item) => win.openSpace(id, item)
                    onClean: (paths, size, saves, title) => win.askClean(paths, size, saves, title)
                }
            }
            Later {
                id: proton
                into: pages
                ProtonPage {
                    anchors { left: rail.right; right: parent.right; top: parent.top; bottom: parent.bottom }
                    visible: win.page === 6
                    onRemoveBuild: build => win.askRemoveBuild(build)
                }
            }
        }

        Item { id: gameHolder; anchors.fill: parent }
        Later {
            id: gamePage
            into: gameHolder
            GamePage {
                anchors.fill: parent
                onClosed: id => { library.select(id); library.focusGrid() }
                onPlay: id => win.play(id)
                onMatch: id => matchDialog.get().ask(id)
                onAchievements: id => achievementsDialog.get().show(id)
            onReports: id => reportsDialog.get().show(id)
                onNews: (id, key) => newsDialog.get().show(id, key)
                onScreenshots: (list, i) => viewer.get().show(list, i)
                onMenu: (id, item, x, y) => win.openMenu(id, item, x, y)
                onStatusMenu: (id, item, x, y) => win.openStatus(id, item, x, y)
            }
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
                PadHint { visible: win.inLibrary && !gameShown; button: "y"; text: qsTr("Search") }
                PadHint { visible: win.inLibrary || win.page === 9 || win.page === 10 && !gameShown; button: "menu"; text: qsTr("Menu") }
                PadHint { visible: !gameShown; button: "shoulders"; text: qsTr("Page") }
            }
        }
    }

    Loader {
        id: couchLoader
        anchors.fill: parent
        // Kept for a while after leaving, as making it takes a moment and its covers are loaded
        active: win.couch || couchKept.running
        visible: win.couch
        focus: win.couch
        onLoaded: item.forceActiveFocus()
        Connections {
            target: win
            function onCouchChanged() {
                if (win.couch) { couchKept.stop(); couchLoader.item?.forceActiveFocus() }
                else { couchKept.restart(); couchLoader.item?.begin() }
            }
        }
        Timer { id: couchKept; interval: 60000 }
        sourceComponent: CouchMode {
            focus: true
            playing: win.playingNow
            windowSeen: win.gameSeen
            lively: win.active
            onPlay: id => win.play(id)
            onMenu: (id, item, x, y) => win.openMenu(id, item, x, y)
            onAchievements: id => achievementsDialog.get().show(id)
            onReports: id => reportsDialog.get().show(id)
                onNews: (id, key) => newsDialog.get().show(id, key)
            onScreenshots: (list, i) => viewer.get().show(list, i)
            onDiscard: id => win.askUninstall(id)
            onSettingsMade: page => { page.picker = filePicker; win.connectSettings(page) }
            onStorageMade: page => { page.gameMenu.connect((id, item) => win.openSpace(id, item)); page.clean.connect((paths, size, saves, title) => win.askClean(paths, size, saves, title)) }
            onDealsMade: page => win.connectDeals(page)
            onPicture: data => yearPicture.get().show(data)
            onShotMenu: (shot, item) => win.openShot(shot, item)
            onProtonMade: page => page.removeBuild.connect(build => win.askRemoveBuild(build))
            onCollectionMenu: (id, item, x, y) => win.collectionMenu(id, item, x, y)
            onNewCollection: collectionDialog.get().begin("")
            onSurprise: surpriseDialog.get().begin()
            onSystemMenu: (item, x, y) => powerMenu.openAt(item, x, y)
        }
    }
    ContextMenu {
        id: dealMenu
        property var entry
        property Item from
        width: 300
        function free(o, item) {
            entry = o
            items = [{ text: o.store ? qsTr("Get it on %1").arg(o.storeName) : qsTr("Get it"), icon: Icons.gift, action: "open:" + o.url }]
                .concat(o.page && o.page !== o.url ? [{ text: qsTr("Read more about it"), icon: Icons.info, action: "open:" + o.page }] : [],
                        [{ separator: true }, { text: qsTr("Don't show it any more"), icon: Icons.eyeOff, action: "hide" }])
            openAt(item, Math.max(0, item.width - width - 16), 48)
        }
        function wished(w, item) {
            entry = w
            items = (w.url ? [{ text: qsTr("Offers on GG.deals"), icon: Icons.deals, action: "open:" + w.url }] : [])
                .concat(w.store ? [{ text: qsTr("Page on Steam"), icon: Icons.steam, action: "open:" + w.store }] : [],
                        Library.deals.hasKey ? [{ text: w.target > 0 ? qsTr("Tell me at another price…") : qsTr("Tell me at a price…"), icon: Icons.bell, action: "price" }] : [],
                        [{ separator: true }, { text: qsTr("Take off the wishlist"), icon: Icons.trash, action: "remove", danger: true }])
            openAt(item, Math.max(0, item.width - width - 16), 52)
        }
        function add(item) {
            items = [{ text: qsTr("Search for a game…"), icon: Icons.search, action: "search" },
                     { text: qsTr("My wishlist from Steam"), icon: Icons.steam, action: "steam", enabled: Library.deals.canImport },
                     { text: qsTr("Links I've copied"), icon: Icons.paste, action: "paste" }]
                .concat(Library.deals.count ? [{ separator: true }, { text: qsTr("Empty the wishlist"), icon: Icons.trash, action: "clear", danger: true }] : [])
            openAt(item, 0, item.height + 6)
        }
        onTriggered: action => {
            if (action.startsWith("open:")) Qt.openUrlExternally(action.slice(5))
            else if (action === "hide") Library.deals.hide(entry.id)
            else if (action === "price") priceDialog.get().ask(entry)
            else if (action === "remove") Library.deals.remove(entry.key)
            else if (action === "search") wishDialog.get().ask()
            else if (action === "steam") Library.deals.importSteam()
            else if (action === "paste") Library.deals.paste()
            else if (action === "clear") {
                confirm.icon = Icons.trash
                confirm.accent = Theme.red
                confirm.ask(qsTr("Empty the wishlist?"), qsTr("All %1 games go, with the prices you're waiting for. Your wishlist on Steam stays as it is.").arg(Library.deals.count), qsTr("Empty it"), () => Library.deals.clear())
            }
        }
    }
    Later { id: bundleDialog; into: win; BundleDialog {} }
    Later { id: wishDialog; into: win; WishDialog {} }
    Later { id: priceDialog; into: win; PriceDialog {} }
    Connections {
        target: Library.deals
        function onAsked(tab) { // a notification was clicked
            if (win.couch) { win.present(); couchLoader.item.openPage("deals"); return }
            win.present()
            deals.get().tab = tab
            win.go(10)
        }
    }
    ContextMenu {
        id: spaceMenu
        property string gameId
        width: 260
        onTriggered: action => {
            const id = gameId
            if (action === "page") { if (win.couch) couchLoader.item.open(id); else { win.page = 0; gamePage.get().show(id) } }
            else if (action === "folder") Library.openFolder(id)
            else if (action === "move") filePicker.pickFolder(qsTr("Where to move %1").arg(Library.get(id).name), "", p => Library.storage.move(id, p))
            else if (action === "stop") Library.storage.stopMove(id)
            else if (action === "uninstall") win.askUninstall(id)
            else if (action === "steam") Qt.openUrlExternally("steam://uninstall/" + Library.get(id).sourceId)
        }
    }
    ContextMenu {
        id: powerMenu
        width: 260
        items: [{ text: qsTr("Settings"), icon: Icons.cog, action: "settings" }, { text: qsTr("Proton versions"), icon: Icons.proton, action: "proton" }, { text: qsTr("Storage"), icon: Icons.storage, action: "storage" }, { text: qsTr("Screenshots"), icon: Icons.pictures, action: "captures" }, { text: qsTr("Deals"), icon: Icons.deals, action: "deals" }, { text: qsTr("News"), icon: Icons.news, action: "news" }, { text: qsTr("Year in review"), icon: Icons.yearReview, action: "year" }, { separator: true }, { text: qsTr("Leave couch mode"), icon: Icons.fullscreenExit, action: "leave" }, { text: qsTr("Exit Pelihalli"), icon: Icons.exit, action: "exit" }]
            .concat(power.can.length ? [{ separator: true }] : [],
                    [["Suspend", qsTr("Sleep"), Icons.powerSleep], ["Reboot", qsTr("Restart the computer"), Icons.restart], ["PowerOff", qsTr("Shut down"), Icons.power]]
                        .filter(p => power.can.includes(p[0])).map(p => ({ text: p[1], icon: p[2], action: p[0] })))
        onTriggered: action => {
            if (["settings", "proton", "storage", "captures", "deals", "news", "year"].includes(action)) couchLoader.item.openPage(action)
            else if (action === "leave") win.couch = false
            else if (action === "exit") Qt.exit(0)
            else if (action === "Suspend") power.ask(action)
            else {
                confirm.icon = Icons.power
                confirm.accent = Theme.red
                confirm.ask(action === "Reboot" ? qsTr("Restart the computer?") : qsTr("Shut down the computer?"),
                            win.playingNow ? qsTr("%1 is still running. What isn't saved in it is lost.").arg(Library.get(win.playingNow).name) : qsTr("Other programs are closed too."),
                            action === "Reboot" ? qsTr("Restart") : qsTr("Shut down"), () => power.ask(action))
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
            case "options": optionsDialog.get().edit(id); break
            case "layout": layoutDialog.get().edit(id); break
            case "saves": savesDialog.get().show(id); break
            case "backups": backupsDialog.get().show(id); break
            case "mods": modsDialog.get().show(id); break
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
                if (!g.hidden) { if (gamePage.item) gamePage.item.gameId = ""; snackbar.show(qsTr("%1 is hidden. Settings can show hidden games.").arg(g.name)); library.focusGrid() }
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
            case "art": artDialog.get().choose(id); break
            case "backlog": win.openStatus(id, anchor.item, anchor.x, anchor.y); break
            case "collections":
                submenu.items = [{ text: qsTr("New collection…"), icon: Icons.plus, action: "newCollection" }]
                    .concat(Library.collections.list.some(c => !c.auto) ? [{ separator: true }] : [],
                        Library.collections.list.filter(c => !c.auto).map(c => ({ text: c.name, icon: Library.collections.has(c.id, id) ? Icons.check : "", action: "collection:" + c.id })))
                submenu.openAt(anchor.item, anchor.x, anchor.y)
                break
            case "copies":
                submenu.items = [{ header: qsTr("Which one to play") }, { text: g.versions ? qsTr("Automatic, the last one played") : qsTr("Automatic, installed ones first"), icon: g.copies.some(c => c.preferred) ? "" : Icons.check, action: "prefer:" }]
                    .concat(g.copies.map(c => ({ text: (c.label || Theme.sourceName(c.source)) + (c.installed && !g.versions ? qsTr(", installed") : ""), icon: c.preferred ? Icons.check : "", action: "prefer:" + c.id })),
                        [{ separator: true }, { text: qsTr("Merge with another…"), icon: Icons.merge, action: "merge" }, { text: qsTr("Show each on its own"), icon: Icons.split, action: "separate" }])
                submenu.openAt(anchor.item, anchor.x, anchor.y)
                break
            case "merge": pickGames.get().mergeFor(id); break
            case "match": matchDialog.get().ask(id); break
            case "edit": gameDialog.get().edit(id); break
            case "instance": if (win.couch && win.visible) { askWindow.quick = true; askWindow.begin() } Library.showInstance(id); break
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
                if (!gameShown) library.focusGrid()
            } else if (action.startsWith("kind:")) {
                Library.setKind(id, action.slice(5))
                if (!gameShown) library.focusGrid()
            } else if (action.startsWith("collection:")) {
                const c = action.slice(11), had = Library.collections.has(c, id), name = Library.collections.list.find(l => l.id === c).name
                Library.collections.put(c, [id], !had)
                snackbar.show((had ? qsTr("Taken out of %1") : qsTr("Added to %1")).arg(name))
                if (!gameShown) library.focusGrid()
            } else if (action === "newCollection") collectionDialog.get().begin(id)
            else if (action === "merge") pickGames.get().mergeFor(id)
            else if (action === "separate" || action.startsWith("prefer:")) {
                if (action === "separate") Library.separate(id); else Library.prefer(id, action.slice(7))
                if (win.couch) couchLoader.item.follow(id); else if (gameShown) gamePage.get().gameId = Library.leadOf(id); else { library.select(id); library.focusGrid() }
            } else if (action.startsWith("shortcut:")) {
                const where = action.slice(9)
                Library.shortcuts.set(menu.gameId, where, !Library.shortcuts.state(menu.gameId)[where])
            } else if (action.startsWith("openEmulator:")) {
                const e = Library.emulators.open(action.slice(13))
                if (e) snackbar.show(e)
            } else if (action.startsWith("proton:")) Library.setProton(id, action.slice(7))
            else if (action === "run") filePicker.pick(qsTr("Choose a program to run"), [], Library.get(id).path, p => Library.runInPrefix(id, p))
            else if (action === "components") components.get().ask(id)
            else if (action === "winecfg") Library.runInPrefix(id, "winecfg")
            else if (action === "prefix") Library.openPrefix(id)
        }
    }
    ContextMenu {
        id: groupMenu
        property string collectionId
        onTriggered: action => {
            const id = collectionId
            if (action === "fill") pickGames.get().fill(id)
            else if (action === "edit") collectionDialog.get().edit(id)
            else if (action === "earlier" || action === "later") { collections.get().currentId = id; Library.collections.move(id, action === "later" ? 1 : -1); if (win.couch) couchLoader.item.backToCollections(); else if (win.collection === "") collections.get().focusCurrent() }
            else {
                confirm.icon = Icons.trash
                confirm.accent = Theme.red
                confirm.ask(qsTr("Delete %1?").arg(Library.collections.list.find(c => c.id === id).name), qsTr("Only the collection goes. The games in it stay in your library."), qsTr("Delete"), () => {
                    Library.collections.remove(id)
                    if (win.couch) couchLoader.item.backToCollections(); else win.go(3)
                })
            }
        }
    }
    Later {
        id: collectionDialog
        into: win
        CollectionDialog {
            // One made on its page opens; one made from a game's menu only gets the game
            onMade: id => { if (game === "") { win.openCollection(id); if (!auto) pickGames.get().fill(id) } else snackbar.show(qsTr("Added to %1").arg(Library.collections.list.find(c => c.id === id).name)) }
        }
    }
    Later { id: pickGames; into: win; PickGamesDialog { onMerged: id => { if (win.couch) couchLoader.item.follow(id); else if (gameShown) gamePage.get().gameId = Library.leadOf(id); else { library.select(id); library.focusGrid() } } } }
    Later { id: components; into: win; ComponentsDialog {} }
    Later { id: artDialog; into: win; ArtDialog { picker: filePicker; onChooseGame: id => gridGames.get().ask(id) } }
    Later { id: gridGames; into: win; GridGameDialog { onChosen: artDialog.get().reload() } }
    Later { id: signIn; into: win; SignInDialog {} }
    Later { id: installDialog; into: win; InstallDialog { picker: filePicker } }
    Later { id: importDialog; into: win; ImportDialog { picker: filePicker } }
    Later { id: consoleFolders; into: win; ConsoleFoldersDialog { picker: filePicker; onAdded: n => snackbar.show(n === 1 ? qsTr("1 game is being added") : qsTr("%1 games are being added").arg(n)) } }
    ContextMenu {
        id: addMenu
        width: 280
        items: [{ text: qsTr("A game's file…"), icon: Icons.controller, action: "file" },
                { text: qsTr("Folders for emulators…"), icon: Icons.handheld, action: "emulators" },
                { text: qsTr("From other launchers…"), icon: Icons.search, action: "launchers" }]
        onTriggered: a => a === "file" ? gameDialog.get().edit("") : a === "emulators" ? consoleFolders.get().ask() : importDialog.get().ask()
    }
    Later { id: ownedDialog; into: win; OwnedDialog {} }
    Later {
        id: troubleDialog
        into: win
        TroubleDialog {
            onPlay: (plain, detailed) => { const problem = Library.playOnce(gameId, plain, detailed); if (problem === "notExecutable") win.play(gameId); else if (problem === "" && win.couch) couchLoader.item.launched() }
            onCopied: snackbar.show(qsTr("Copied, without the name of your home folder"))
            onAct: (action, value) => {
                const g = Library.get(gameId)
                if (action === "components") components.get().ask(gameId, value)
                else if (action === "allow") { if (Library.makeExecutable(gameId)) win.play(gameId) }
                else if (action === "options") optionsDialog.get().edit(gameId)
                else if (action === "check") { if (g.source === "steam") Qt.openUrlExternally("steam://validate/" + g.sourceId); else Library.stores.repair(gameId) }
                else if (action === "steam") Qt.openUrlExternally("steam://open/main")
                else if (action === "properties") Qt.openUrlExternally("steam://gameproperties/" + g.sourceId)
                else if (action === "mods") modsDialog.get().show(gameId)
                else if (action === "storage") { if (win.couch) couchLoader.item.openPage("storage"); else win.go(7) }
            }
        }
    }
    Later { id: optionsDialog; into: win; OptionsDialog { onTroubled: id => troubleDialog.get().show(id, ""); onCopied: snackbar.show(qsTr("Copied. Paste it in the game's properties in Steam.")) } }
    Later { id: surpriseDialog; into: win; SurpriseDialog { onChosen: id => win.couch ? couchLoader.item.open(id) : gamePage.get().show(id) } }
    Later { id: savesDialog; into: win; SavesDialog {} }
    SavesQuestion { id: savesQuestion }
    Later { id: backupsDialog; into: win; BackupsDialog { picker: filePicker } }
    Later { id: yearPicture; into: win; YearPicture { onSaved: path => snackbar.show(qsTr("Saved as %1").arg(path)); onFailed: snackbar.show(qsTr("The picture couldn't be saved.")) } }
    Later { id: modsDialog; into: win; ModsDialog { picker: filePicker; onSettings: if (win.couch) couchLoader.item.openPage("settings"); else win.go(8) } }
    Connections {
        target: Library.archive
        function onChecked(a) {
            confirm.icon = Icons.archive
            confirm.accent = Theme.orange
            confirm.ask(qsTr("Put this backup back?"), qsTr("It's from %1, made on %2 with Pelihalli %3, and has %4 games and %5 notes. %6 What's here now is replaced, and kept in Pelihalli's folder until the next time.")
                .arg(Theme.moment(a.made)).arg(a.computer).arg(a.version).arg(a.games).arg(a.notes).arg(a.keys ? qsTr("Sign-ins and keys are in it.") : qsTr("Sign-ins and keys stay as they are.")),
                qsTr("Put it back"), () => { if (Library.idle()) Library.archive.restore(); else snackbar.show(qsTr("Wait until no game is running and nothing is being downloaded."), true) })
        }
    }
    Connections {
        target: Library.saves
        function onQuestionChanged() { if (Library.saves.question.id && !win.visible) win.present() }
    }
    Later { id: matchDialog; into: win; MatchDialog {} }
    Later { id: achievementsDialog; into: win; AchievementsDialog {} }
    Later { id: reportsDialog; into: win; ReportsDialog { onCopied: snackbar.show(qsTr("Copied. Paste it in the game's properties in Steam.")) } }
    Later { id: layoutDialog; into: win; LayoutDialog { onCopied: snackbar.show(qsTr("Copied")) } }
    Later { id: newsDialog; into: win; NewsDialog {} }
    Later { id: viewer; into: win; ScreenshotViewer { onMenu: (shot, item) => win.openShot(shot, item) } }
    ContextMenu {
        id: shotMenu
        property var shot: ({})
        width: 260
        items: [{ text: shot.video ? qsTr("Play it") : qsTr("Open with another program"), icon: shot.video ? Icons.play : Icons.open, action: "open" }, { text: qsTr("Copy"), icon: Icons.copy, action: "copy" }, { text: qsTr("Open folder"), icon: Icons.folder, action: "folder" }]
            .concat(shot.video ? [] : [{ text: qsTr("Use as the game's background"), icon: Icons.brush, action: "hero" }],
                    (viewer.item?.visible ?? false) && !win.couch && gameShown ? [] : [{ text: qsTr("Open the game's page"), icon: Icons.controller, action: "page" }],
                    [{ separator: true }, { text: qsTr("Put in the trash"), icon: Icons.trash, action: "trash", danger: true }])
        onTriggered: action => {
            const s = shot
            if (action === "open") Library.captures.openFile(s.path)
            else if (action === "copy") Library.captures.copy(s.path)
            else if (action === "folder") Library.captures.showInFolder(s.path)
            else if (action === "hero") { Library.online.useFile(s.id, "hero", s.path); snackbar.show(qsTr("It's the background of %1 now").arg(s.name)) }
            else if (action === "page") { viewer.get().close(); if (win.couch) couchLoader.item.open(s.id); else { win.page = 0; gamePage.get().show(s.id) } }
            else if (action === "trash") { Library.captures.trash(s.path); viewer.get().drop(s.path) }
        }
    }
    Later { id: padSetup; into: win; PadSetup {} }
    ConfirmDialog { id: confirm }
    FilePicker { id: filePicker; builtIn: win.couch }
    Later {
        id: gameDialog
        into: win
        GameDialog {
            picker: filePicker
            onSaved: (id, added) => {
                if (!added) return
                snackbar.show(qsTr("%1 is in your library").arg(Library.get(id).name))
                gamePage.get().show(id)
            }
        }
    }
    Later { id: osk; into: win; OnScreenKeyboard {} }
    // Achievements that unlock, on top of the game
    // The overlay over a game. Steam's games can have it as well as Steam's own.
    readonly property bool overlaid: Layer.works && Settings.overlay && onNow !== ""
    readonly property bool overlayOpen: overlayLoader.item?.open ?? false
    function toggleOverlay() { if (overlayOpen || (overlaid && Library.hotkey.onGame())) overlayLoader.item.toggle(onNow) }
    onOnNowChanged: { // it's over
        if (overlayOpen) overlayLoader.item.leave()
        if (onNow === "") { noticeLoader.item?.cancel(); Library.recorder.stop() }
    }
    function lasting(s) { return s < 60 ? qsTr("%1 seconds").arg(s) : s === 60 ? qsTr("minute") : qsTr("%1 minutes").arg(s / 60) }
    function saveReplay() {
        if (Library.recorder.replaying) Library.recorder.saveReplay()
        else tell(!Settings.replay ? qsTr("Instant replay is off. Settings has it, under Overlay and recording.") : onNow === "" ? qsTr("There's no game on") : qsTr("The instant replay hasn't begun yet"), "bad")
    }
    Binding { target: Library.recorder; property: "replayWanted"; value: Settings.replay && win.onNow !== "" }
    Binding { target: Input; property: "holdCapture"; value: Library.recorder.replaying }
    Connections { target: Settings; function onChanged() { Library.recorder.follow(); Library.steamLines.follow() } }
    function toggleRecording() {
        const notice = noticeLoader.item
        if (Library.recorder.recording) Library.recorder.stop()
        else if (Library.recorder.saving) return
        else if (notice?.then) notice.cancel() // changed their mind before it began
        else if (onNow === "") tell(qsTr("There's no game on to record"), "bad")
        else if (!Library.recorder.works) tell(qsTr("Recording needs GPU Screen Recorder, which isn't installed."), "bad")
        else if (notice) notice.show(qsTr("Recording"), "live", () => { if (win.onNow !== "") Library.recorder.start() })
        else Library.recorder.start()
    }
    // Where it's seen: in the overlay, over the game or in the window
    function tell(text, kind) {
        if (overlayOpen) overlayLoader.item.say(text)
        else if (noticeLoader.item && !win.active) noticeLoader.item.show(text, kind)
        else snackbar.show(text, kind === "bad")
    }
    Loader { id: noticeLoader; active: Layer.works; sourceComponent: RecordNotice {} }
    Connections {
        target: Library.recorder
        function onSaved(path, seconds) { win.tell(qsTr("Recording saved, %1:%2").arg(Math.floor(seconds / 60)).arg(String(seconds % 60).padStart(2, "0")), "") }
        function onReplaySaved(path, seconds) { Input.rumble(); win.tell(qsTr("Saved the last %1").arg(win.lasting(seconds)), "") }
        function onFailed(text) { win.tell(text, "bad") }
    }
    Loader {
        id: overlayLoader
        property bool keep: false // until it has faded out, and a moment later: it can't go while it's telling that
        active: win.overlaid || keep
        Connections {
            target: overlayLoader.item
            function onVisibleChanged() { if (overlayLoader.item.visible) overlayLoader.keep = true; else Qt.callLater(() => overlayLoader.keep = overlayLoader.item?.visible ?? false) }
        }
        sourceComponent: Overlay { onCloseGame: id => Library.stop(id); onRecord: { if (!Library.recorder.recording) leave(); win.toggleRecording() } onReplay: win.saveReplay() }
    }
    Binding { target: Library.hotkey; property: "keys"; value: Settings.overlayKeys }
    Binding { target: Library.hotkey; property: "active"; value: win.overlaid }
    Binding { target: Library.hotkey; property: "held"; value: win.overlayOpen }
    Binding { target: Input; property: "overlayButton"; value: win.overlaid ? Settings.overlayPad : "" }
    Binding { target: Input; property: "window"; value: win.overlayOpen ? overlayLoader.item : null }
    Binding { target: Input; property: "alone"; value: win.overlayOpen }
    Connections { target: Library.hotkey; function onLeft() { if (win.overlayOpen) overlayLoader.item.leave(true) } }
    Connections { target: Input; function onOverlayAsked() { if (!win.overlayOpen) win.toggleOverlay() } }
    Loader {
        id: cardLoader
        active: Layer.works && Settings.achievementCards
        sourceComponent: AchievementCard {}
        onItemChanged: Library.showsCards(!!item)
    }

    Connections {
        target: Library
        // The first start has no games until the first scan is done
        function onScanningChanged() { if (Library.ready && !win.settled) { win.settled = true; if (win.inLibrary && !gameShown && Input.device === "mouse") library.focusGrid() } }
        function onStumbled(id, text) {
            if (overlayLoader.item && win.overlayOpen) overlayLoader.item.leave()
            if (!win.visible && !win.aside) win.present()
            if (win.couch) couchLoader.item?.landed() // or closing the dialog would go back to waiting for the game
            troubleDialog.get().show(id, text) // in couch mode it may only be seen once that is back
        }
        function onAchieved(what) { cardLoader.item?.show(what) }
        function onMessage(text) { snackbar.show(text) }
        function onFailed(text) { if (win.overlayOpen) { overlayLoader.item.shot(text); return } if (!win.visible && !win.aside) win.present(); snackbar.show(text, true) }
    }
    Connections {
        target: Proton
        function onMessage(text) { snackbar.show(text) }
        function onFailed(text) { snackbar.show(text, true) }
    }
    Snackbar { id: snackbar }
}
