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
    visible: true
    title: "Pelihalli"
    color: Theme.bg

    readonly property var pageInfo: [
        { icon: Icons.games, label: qsTr("Library"), page: 0 },
        { icon: Icons.disk, label: qsTr("Installed"), page: 1 },
        { icon: Icons.star, label: qsTr("Favourites"), page: 2 },
        { icon: Icons.downloads, label: qsTr("Downloads"), page: 3 },
        { icon: Icons.proton, label: qsTr("Proton"), page: 4 },
        { icon: Icons.cog, label: qsTr("Settings"), page: 5, bottom: true }
    ]
    readonly property Item other: page === 3 ? downloads : page === 4 ? proton : settings
    property int page: 0
    property bool settled: false
    readonly property bool inLibrary: page < 3
    function go(i) {
        if (gamePage.shown) gamePage.close()
        page = i
        if (inLibrary) library.focusGrid()
        else { other.reset(); if (!Nav.first(other)) rail.focusCurrent() }
    }
    // Up and down stay in the rail or on the page; left and right cross between them
    function moveFocus(key) {
        if (key === Qt.Key_Left || key === Qt.Key_Right) return Nav.move(root, key)
        const here = rail.activeFocus ? rail : inLibrary ? library : other
        if (Nav.move(here, key)) return true
        if (!inLibrary && !rail.activeFocus && key === Qt.Key_Down) here.toEnd()
        return false
    }
    function toggleFullscreen() { visibility = visibility === Window.FullScreen ? Window.Windowed : Window.FullScreen }

    // Colours: Tokyo Night or from the wallpaper on this window's screen (same engine as Kansio and Kuva)
    Binding { target: Theme; property: "pal"; value: ColorScheme.colors }
    Binding { target: ColorScheme; property: "mode"; value: Settings.colorMode }
    Binding { target: ColorScheme; property: "screenName"; value: win.screen ? win.screen.name : "" }
    Component.onCompleted: {
        ColorScheme.refresh()
        if (wantFullscreen || Settings.startFullscreen) visibility = Window.FullScreen
        library.focusGrid()
    }

    function play(id) {
        const g = Library.get(id)
        if (!g.installed && (g.source === "epic" || g.source === "gog")) {
            if (g.partial) Library.stores.resume(id)
            else installDialog.ask(id)
            return
        }
        if (Library.play(id) !== "notExecutable") return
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
        const job = Library.stores.jobs[id], idle = !g.state && !job
        menu.gameId = id
        menu.anchor = { item: item, x: x, y: y }
        menu.items = [
            { text: g.state ? qsTr("Playing now") : job ? qsTr("Stop") : !g.installed ? (!store ? qsTr("Install in %1").arg(Theme.sourceName(g.source)) : g.partial ? qsTr("Continue installing") : qsTr("Install…")) : g.kind === "tool" ? qsTr("Start") : qsTr("Play"), icon: job ? Icons.stop : g.installed ? Icons.play : Icons.download, action: job ? "stopJob" : "play", enabled: !g.state && (g.startable || !g.installed) },
            { text: g.favorite ? qsTr("Remove from favourites") : qsTr("Add to favourites"), icon: g.favorite ? Icons.star : Icons.starOutline, action: "favorite" },
            { text: g.hidden ? qsTr("Stop hiding") : qsTr("Hide"), icon: g.hidden ? Icons.eye : Icons.eyeOff, action: "hide" },
            { text: qsTr("Open folder"), icon: Icons.folder, action: "folder", enabled: !!g.installed }
            , { text: qsTr("Artwork…"), icon: Icons.brush, action: "art" }
            , { text: qsTr("Move to…"), icon: Icons.move, action: "kinds" }
        ].concat(store ? (g.windows ? [{ text: qsTr("Proton and Windows…"), icon: Icons.proton, action: "windows" }] : []).concat([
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
                     : own ? (g.windows ? [{ text: qsTr("Proton and Windows…"), icon: Icons.proton, action: "windows" }] : []).concat([
                        { text: qsTr("Find the game…"), icon: Icons.search, action: "match" },
                        { text: qsTr("Edit"), icon: Icons.pencil, action: "edit" }, { separator: true },
                        { text: qsTr("Remove from library"), icon: Icons.trash, action: "remove", danger: true, enabled: !g.state }])
                     : [{ text: qsTr("Show in Steam"), icon: Icons.steam, action: "steam" },
                        { text: qsTr("Steam properties"), icon: Icons.tune, action: "properties", enabled: !!g.installed }])
        menu.openAt(item, x, y)
    }

    Shortcut { sequence: "F11"; onActivated: win.toggleFullscreen() }
    Shortcut { sequence: "Ctrl+1"; onActivated: win.go(0) }
    Shortcut { sequence: "Ctrl+2"; onActivated: win.go(1) }
    Shortcut { sequence: "Ctrl+3"; onActivated: win.go(2) }
    Shortcut { sequence: "Ctrl+4"; onActivated: win.go(3) }
    Shortcut { sequence: "Ctrl+5"; onActivated: win.go(4) }
    Shortcut { sequence: "Ctrl+,"; onActivated: win.go(5) }
    Shortcut { sequence: "Ctrl+Tab"; onActivated: win.go((win.page + 1) % 6) }
    Shortcut { sequence: "Ctrl+Shift+Tab"; onActivated: win.go((win.page + 5) % 6) }
    Shortcut { sequence: "Ctrl+F"; onActivated: { if (!win.inLibrary || gamePage.shown) win.go(0); library.focusSearch() } }
    Shortcut { sequence: "Ctrl+D"; onActivated: if (gamePage.shown) gamePage.toggleFavorite(); else if (win.inLibrary) library.toggleFavorite() }
    Shortcut { sequence: "Ctrl+N"; onActivated: gameDialog.edit("") }
    Shortcut { sequence: "Ctrl+R"; onActivated: Library.rescan() }
    Shortcut { sequences: ["Ctrl+Q", "Ctrl+W"]; onActivated: Qt.quit() }

    FocusScope {
        id: root
        anchors.fill: parent
        focus: true

        // Whatever a control doesn't use itself ends up here
        Keys.onPressed: event => {
            event.accepted = true
            if (event.key === Qt.Key_F14) { if (win.inLibrary) library.focusSearch(); else win.go(0) }
            else if (event.key === Qt.Key_F15) win.go((win.page + 5) % 6)
            else if (event.key === Qt.Key_F16) win.go((win.page + 1) % 6)
            else if (event.key === Qt.Key_Escape) {
                if (win.inLibrary && library.back()) return
                if (!win.inLibrary) win.go(0)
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
                onOpenGame: id => gamePage.show(id)
                onGameMenu: (id, item, x, y) => win.openMenu(id, item, x, y)
                onAddGame: gameDialog.edit("")
            }
            SettingsPage {
                id: settings
                anchors { left: rail.right; right: parent.right; top: parent.top; bottom: parent.bottom }
                visible: win.page === 5
                onSetUpPad: padSetup.begin()
                onFindInstalled: importDialog.ask()
                onSignIn: store => signIn.begin(store)
                onSetUpLauncher: source => win.setUpLauncher(source)
                onListGames: source => ownedDialog.begin(source)
                onRemoveLauncher: source => win.askRemoveLauncher(source)
            }
            DownloadsPage {
                id: downloads
                anchors { left: rail.right; right: parent.right; top: parent.top; bottom: parent.bottom }
                visible: win.page === 3
                onOpenGame: id => { win.page = 0; gamePage.show(id) }
                onDiscard: id => win.askUninstall(id)
            }
            ProtonPage {
                id: proton
                anchors { left: rail.right; right: parent.right; top: parent.top; bottom: parent.bottom }
                visible: win.page === 4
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
            case "art": artDialog.choose(id); break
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
            if (action.startsWith("kind:")) {
                Library.setKind(id, action.slice(5))
                if (!gamePage.shown) library.focusGrid()
            } else if (action.startsWith("proton:")) Library.setProton(id, action.slice(7))
            else if (action === "run") files.pick(qsTr("Choose a program to run"), [], Library.get(id).path, p => Library.runInPrefix(id, p))
            else if (action === "components") components.ask(id)
            else if (action === "winecfg") Library.runInPrefix(id, "winecfg")
            else if (action === "prefix") Library.openPrefix(id)
        }
    }
    ComponentsDialog { id: components }
    ArtDialog { id: artDialog; picker: files; onChooseGame: id => gridGames.ask(id) }
    GridGameDialog { id: gridGames; onChosen: artDialog.reload() }
    SignInDialog { id: signIn }
    InstallDialog { id: installDialog; picker: files }
    ImportDialog { id: importDialog; picker: files }
    OwnedDialog { id: ownedDialog }
    OptionsDialog { id: optionsDialog }
    SavesDialog { id: savesDialog }
    SavesQuestion { id: savesQuestion }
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
        function onFailed(text) { snackbar.show(text, true) }
    }
    Connections {
        target: Proton
        function onMessage(text) { snackbar.show(text) }
        function onFailed(text) { snackbar.show(text, true) }
    }
    Snackbar { id: snackbar }
}
