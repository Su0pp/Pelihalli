import QtQuick
import QtQuick.Window

// One game: its artwork across the top, play, and its numbers.
Rectangle {
    id: page
    property string gameId
    // Follows the library, so playtime and state are live
    readonly property var game: gameId === "" ? ({}) : Library.get(gameId, Library.revision)
    readonly property var info: gameId === "" ? ({}) : Library.online.info(gameId, Library.online.revision)
    readonly property var shots: info.screenshots ?? []
    readonly property bool shown: gameId !== ""
    readonly property string needs: game.emulated && Library.emulators.list ? Library.emulators.needs(game.platform, game.proton ?? "") : ""
    readonly property var emulator: {
        if (!game.emulated || !Library.emulators.list) return null
        const all = Library.emulators.choices(game.platform), wanted = Library.emulators.choice(game.platform)
        return all.find(e => e.id === game.proton) ?? all.find(e => e.id === wanted) ?? null
    }
    readonly property var own: shown ? Library.captures.of(gameId, Library.captures.revision).slice(0, 30) : []
    readonly property bool steam: game.source === "steam"
    readonly property bool fromStore: Theme.isStore(game.source)
    // The same game from other stores, with this one among them
    readonly property var copies: game.copies ?? []
    readonly property var compat: gameId === "" ? ({}) : Library.compat.info(gameId, Library.compat.revision + Library.online.revision)
    readonly property var saves: Library.saves.state(gameId, Library.saves.revision)
    readonly property var mods: shown && Library.mods.covers(gameId, Library.revision) ? Library.mods.state(gameId, Library.mods.revision) : ({})
    readonly property var backup: shown && Library.backups.covers(gameId, Library.revision) ? Library.backups.state(gameId, Library.backups.revision) : ({})
    readonly property var awards: shown ? Library.achievements.of(gameId, Library.achievements.revision) : ({ items: [], total: 0 })
    readonly property var job: Library.stores.jobs[gameId]
    // Soundtracks and Proton itself have nothing to start: their button opens the folder
    readonly property bool opens: !!game.installed && !game.startable
    readonly property string state_: game.state ?? ""
    signal closed(string id)
    signal play(string id)
    signal menu(string id, Item item, real x, real y)
    signal statusMenu(string id, Item item, real x, real y)
    signal match(string id)
    signal openSaves(string id)
    signal achievements(string id)
    signal reports(string id)
    signal news(string id, string key)
    signal screenshots(var list, int index)

    function show(id) { gameId = id; scroller.contentY = 0; Library.online.open(id); Library.compat.open(id); Library.achievements.open(id); Library.beats.open(id); Library.news.open(id); playButton.forceActiveFocus(Qt.TabFocusReason) }
    function toggleFavorite() { Library.setFavorite(gameId, !game.favorite) }
    function close() { const id = gameId; gameId = ""; closed(id) }
    // Which game it is on Steam may only be known now
    onInfoChanged: if (shown) Library.compat.open(gameId)
    onGameChanged: if (shown && game.id === undefined) close() // removed meanwhile

    color: Theme.bg
    visible: opacity > 0
    enabled: shown
    opacity: shown ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: Theme.fast } }

    MouseArea { anchors.fill: parent; hoverEnabled: true; onWheel: {} } // nothing reaches the grid below

    Flickable {
        id: scroller
        anchors.fill: parent
        contentHeight: body.y + body.height + 96
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        WheelScroll { flickable: scroller }

    Item {
        id: top
        anchors { top: parent.top; left: parent.left; right: parent.right }
        height: Math.max(280, page.height * 0.52)

        // Without a hero picture: the game's colour and a big shape
        Rectangle {
            anchors.fill: parent
            visible: !hero.ready
            readonly property color accent: Theme.nameColor(page.game.name ?? "")
            color: Qt.tint(Theme.bg, Theme.tint(accent, 0.14))
            clip: true
            ExpressiveShape {
                anchors { right: parent.right; rightMargin: -width * 0.12; verticalCenter: parent.verticalCenter }
                width: parent.height * 1.15; height: width
                color: Theme.tint(parent.accent, 0.12)
                lobesA: 9; depthA: 0.08
            }
        }
        Picture {
            id: hero
            anchors.fill: parent
            path: page.shown ? page.game.hero ?? "" : ""
            opacity: ready ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.medium } }
        }
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0; color: Theme.tint(Theme.bg, 0.35) }
                GradientStop { position: 0.35; color: Theme.tint(Theme.bg, 0.05) }
                GradientStop { position: 1; color: Theme.bg }
            }
        }

        Image {
            id: logo
            anchors { left: parent.left; leftMargin: 56; bottom: parent.bottom; bottomMargin: 28 }
            width: Math.min(420, parent.width * 0.4)
            height: Math.min(190, parent.height * 0.42)
            fillMode: Image.PreserveAspectFit
            horizontalAlignment: Image.AlignLeft
            verticalAlignment: Image.AlignBottom
            source: page.shown ? Theme.file(page.game.logo) : ""
            sourceSize.width: 420 * Screen.devicePixelRatio
            asynchronous: true
            smooth: true
        }
        Text {
            anchors { left: parent.left; leftMargin: 56; right: parent.right; rightMargin: 56; bottom: parent.bottom; bottomMargin: 28 }
            visible: logo.status !== Image.Ready
            text: page.game.name ?? ""
            color: Theme.text
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            font { family: Theme.font; pixelSize: 48; weight: Font.DemiBold }
        }
    }

    Column {
        id: body
        anchors { top: top.bottom; topMargin: 8; left: parent.left; leftMargin: 56; right: parent.right; rightMargin: 56 }
        spacing: 24
        Row {
            spacing: 12
            Button {
                id: playButton
                kind: "filled"
                large: true
                property bool atTop: true
                enabled: !page.job || (page.job.step !== "stopping" && page.job.action !== "uninstall")
                accent: page.state_ === "running" || page.state_ === "stopping" ? (page.steam ? Theme.green : Theme.red) : page.job ? Theme.red : Theme.blue
                icon: page.job ? Icons.stop : page.state_ !== "" ? (page.steam ? Icons.controller : Icons.stop) : page.opens ? Icons.folder : page.game.installed ? Icons.play : Icons.download
                text: page.job ? (page.job.step === "waiting" ? qsTr("Don't wait") : qsTr("Stop"))
                    : page.state_ === "starting" ? (page.saves.busy ? qsTr("Syncing saves…") : qsTr("Starting…"))
                    : page.state_ === "stopping" ? qsTr("Force stop")
                    : page.state_ === "running" ? (page.steam ? qsTr("Playing now") : qsTr("Stop"))
                    : page.opens ? qsTr("Open folder") : page.game.installed ? (page.game.kind === "tool" ? qsTr("Start") : qsTr("Play")) : page.steam || Theme.isLauncher(page.game.source) ? qsTr("Install in %1").arg(Theme.sourceName(page.game.source)) : page.game.partial ? qsTr("Continue installing") : qsTr("Install")
                onClicked: {
                    if (page.job) Library.stores.cancel(page.gameId)
                    else if (page.opens) Library.openFolder(page.gameId)
                    else if (page.state_ === "") page.play(page.gameId)
                    else if (!page.steam || page.state_ === "starting") Library.stop(page.gameId)
                }
            }
            Button {
                property bool atTop: true
                large: true
                visible: !!page.game.update && !page.job && page.state_ === ""
                icon: Icons.update
                text: qsTr("Update")
                onClicked: { Library.stores.update(page.gameId); playButton.forceActiveFocus(Qt.TabFocusReason) }
            }
            IconButton {
                property bool atTop: true
                size: 56
                iconSize: 24
                checked: !!page.game.favorite
                icon: page.game.favorite ? Icons.star : Icons.starOutline
                tip: page.game.favorite ? qsTr("Remove from favourites") : qsTr("Add to favourites")
                onClicked: Library.setFavorite(page.gameId, !page.game.favorite)
            }
            IconButton {
                id: backlog
                property bool atTop: true
                visible: page.game.kind === "game"
                size: 56
                iconSize: 24
                checked: !!page.game.status
                icon: Theme.statusIcon(page.game.status)
                tip: Theme.statusName(page.game.status) || qsTr("Backlog")
                onClicked: page.statusMenu(page.gameId, backlog, 0, backlog.height + 8)
            }
            IconButton {
                id: more
                property bool atTop: true
                size: 56
                iconSize: 24
                icon: Icons.dots
                tip: qsTr("More")
                onClicked: page.menu(page.gameId, more, 0, more.height + 8)
            }
        }
        Column {
            width: Math.min(parent.width, 560)
            spacing: 8
            visible: !!page.job
            Text {
                text: page.job ? Theme.jobText(page.job, true) : ""
                color: Theme.textDim
                font { family: Theme.font; pixelSize: Theme.textBody }
            }
            Rectangle {
                width: parent.width
                height: 8; radius: 4
                color: Theme.surfaceHighest
                Rectangle {
                    width: Math.max(height, parent.width * (page.job ? page.job.progress : 0))
                    height: parent.height; radius: 4
                    color: Theme.blue
                    Behavior on width { NumberAnimation { duration: Theme.medium } }
                }
            }
        }
        Flow {
            width: parent.width
            spacing: 10
            StatChip { visible: page.game.kind === "game" || (page.game.playtime ?? 0) > 0; icon: Icons.clock; label: qsTr("Playtime"); value: Theme.duration(page.game.playtime ?? 0) }
            StatChip { visible: page.game.kind === "game" || (page.game.lastPlayed ?? 0) > 0; icon: Icons.calendar; label: qsTr("Last played"); value: Theme.when(page.game.lastPlayed ?? 0) }
            StatChip { visible: (page.game.size ?? 0) > 0 && !!page.game.installed; icon: Icons.disk; label: qsTr("Size"); value: Qt.locale().formattedDataSize(page.game.size ?? 0) }
            StatChip { visible: !!page.game.emulated; icon: Icons.handheld; label: qsTr("Console"); value: Theme.sourceName("rom:" + page.game.platform) }
            StatChip { visible: !!page.emulator; icon: Icons.chip; label: qsTr("Runs with"); value: page.emulator?.name ?? "" }
            StatChip { visible: page.copies.length < 2 && !page.game.emulated && page.game.source !== "minecraft"; icon: Theme.sourceIcon(page.game.source); label: qsTr("From"); value: Theme.sourceName(page.game.source) }
            StatChip { visible: !!page.game.instance; icon: Icons.cube; label: "Minecraft"; value: page.game.instance ?? "" }
            StatChip { visible: !!page.game.windows; icon: Icons.proton; label: qsTr("Runs with"); value: Proton.nameOf(page.game.proton || Settings.defaultProton) }
            StatChip { visible: !!page.saves.supported && !!page.game.installed; icon: Theme.savesIcon(page.saves); label: qsTr("Cloud saves"); value: Theme.savesText(page.saves) }
            StatChip { visible: (page.mods.count ?? 0) > 0; icon: Icons.puzzle; label: qsTr("Mods"); value: !page.mods.on ? qsTr("off") : page.mods.updates ? qsTr("%1, %2 to update").arg(page.mods.count).arg(page.mods.updates) : page.mods.count }
            StatChip { visible: !!page.backup.last; icon: Icons.saveBackup; label: qsTr("Saves backed up"); value: Theme.moment(page.backup.last) }
            StatChip {
                visible: !!page.compat.tier && page.game.platform !== "linux"
                icon: Icons.trophy; iconColor: Theme.tierColor(page.compat.tier)
                label: "ProtonDB"; value: Theme.rating(page.compat)
                link: page.compat.page ?? ""
                tip: page.compat.trending && page.compat.trending !== page.compat.tier ? qsTr("Lately %1").arg(Theme.tierName(page.compat.trending)) : ""
            }
            StatChip {
                visible: !!page.compat.antiCheat
                icon: ["broken", "denied", "planned"].includes(page.compat.antiCheat) ? Icons.shieldAlert : Icons.shieldCheck
                iconColor: Theme.antiCheatColor(page.compat.antiCheat)
                label: page.compat.names ?? ""; value: Theme.antiCheatName(page.compat.antiCheat)
                link: page.compat.antiCheatPage ?? ""
                tip: "Are We Anti-Cheat Yet?"
            }
        }
        Flow {
            width: parent.width
            spacing: 10
            visible: page.copies.length > 1
            Text { height: 40; verticalAlignment: Text.AlignVCenter; text: page.game.versions ? qsTr("Version") : qsTr("Play from"); color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
            Repeater {
                model: page.copies
                Chip {
                    required property var modelData
                    icon: Theme.sourceIcon(modelData.source)
                    text: modelData.label || Theme.sourceName(modelData.source)
                    note: modelData.installed && !page.game.versions ? qsTr("installed") : ""
                    checked: modelData.id === page.gameId
                    onClicked: if (!checked) { const id = modelData.id; playButton.forceActiveFocus(Qt.TabFocusReason); Library.prefer(page.gameId, id); page.gameId = id; Library.online.open(id); Library.compat.open(id); Library.achievements.open(id); Library.beats.open(id); Library.news.open(id) }
                }
            }
        }
        Row {
            visible: page.needs !== ""
            spacing: 10
            Icon { path: Icons.shieldAlert; size: 20; color: Theme.orange }
            Text { width: Math.min(page.width - 140, 860); text: page.needs; color: Theme.textDim; wrapMode: Text.Wrap; textFormat: Text.PlainText; font { family: Theme.font; pixelSize: Theme.textSmall } }
        }
        AchievementsCard { visible: page.awards.total > 0; width: Math.min(parent.width, 900); awards: page.awards; onOpened: page.achievements(page.gameId) }
        ReportCard { width: Math.min(parent.width, 900); height: implicitHeight; gameId: page.gameId; onOpened: page.reports(page.gameId) }
        BeatCard { width: Math.min(parent.width, 900); height: implicitHeight; gameId: page.gameId; played: page.game.playtime ?? 0 }
        NewsCard { width: Math.min(parent.width, 900); height: implicitHeight; gameId: page.gameId; onOpened: key => page.news(page.gameId, key) }
        NoteBox { width: Math.min(parent.width, 900); height: implicitHeight; gameId: page.gameId; canOpen: true; limit: 340 }
        Text {
            width: Math.min(parent.width, 900)
            visible: page.awards.total === 0 && (page.awards.note ?? "") !== ""
            text: page.awards.note ?? ""
            color: Theme.textMuted
            wrapMode: Text.Wrap
            font { family: Theme.font; pixelSize: Theme.textSmall }
        }
        Text {
            width: parent.width
            visible: !page.steam && (page.game.path ?? "") !== ""
            text: page.game.path ?? ""
            color: Theme.textFaint
            elide: Text.ElideMiddle
            font { family: Theme.font; pixelSize: Theme.textSmall }
        }

        Column {
            width: Math.min(parent.width, 900)
            spacing: 12
            visible: page.info.state === "ready"
            Text {
                width: parent.width
                visible: text !== ""
                text: page.info.description ?? ""
                color: Theme.text
                wrapMode: Text.Wrap
                lineHeight: 1.35
                font { family: Theme.font; pixelSize: Theme.textTitle }
            }
            Grid {
                columns: 2
                columnSpacing: 20
                rowSpacing: 6
                Repeater {
                    // Flat pairs of label and value, so the grid lines them up
                    model: [[qsTr("Developer"), page.info.developers], [qsTr("Publisher"), page.info.publishers], [qsTr("Released"), page.info.released],
                            [qsTr("Genres"), page.info.genres], [page.info.scoreFrom, page.info.score > 0 ? qsTr("%1 / 100").arg(page.info.score) : ""],
                            [qsTr("Info from"), page.info.source]].filter(p => p[1]).reduce((all, p) => all.concat(p), [])
                    Text {
                        required property var modelData
                        required property int index
                        width: index % 2 ? Math.min(implicitWidth, 700) : implicitWidth
                        text: modelData
                        color: index % 2 ? Theme.textDim : Theme.textMuted
                        elide: Text.ElideRight
                        font { family: Theme.font; pixelSize: Theme.textBody }
                    }
                }
            }
        }
        SpecsCard {
            width: Math.min(parent.width, 900)
            needs: page.info.needs ?? ({})
            runsNatively: page.game.platform === "linux" || (!page.game.windows && !page.game.proton && needs.linux !== undefined)
            installed: !!page.game.installed
        }
        Row {
            spacing: 12
            visible: text.text !== ""
            Text {
                id: text
                anchors.verticalCenter: parent.verticalCenter
                text: page.info.state === "loading" ? qsTr("Looking for info…")
                    : page.info.state === "failed" ? qsTr("The info couldn't be loaded.")
                    : page.info.state === "none" && page.info.match !== "none" ? page.game.source === "minecraft" && !Library.online.hasIgdbKeys ? qsTr("Info about Minecraft comes from IGDB, which needs keys from Settings.") : page.game.emulated && !Library.online.hasIgdbKeys ? qsTr("Info about console games comes from IGDB, which needs keys from Settings.") : qsTr("No info was found for this name.") : ""
                color: Theme.textMuted
                font { family: Theme.font; pixelSize: Theme.textBody }
            }
            Button { visible: !page.steam && page.game.source !== "minecraft" && page.info.state === "none" && page.info.match !== "none"; icon: Icons.search; text: qsTr("Find the game"); onClicked: page.match(page.gameId) }
        }
        Text { visible: page.own.length > 0; text: qsTr("Yours"); color: Theme.textDim; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
        ScreenshotStrip { x: -56; width: page.width; side: 56; shots: page.own; onChosen: i => page.screenshots(page.own, i) }
        Text { visible: page.own.length > 0 && page.shots.length > 0; text: qsTr("From the store"); color: Theme.textDim; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
        ScreenshotStrip { x: -56; width: page.width; side: 56; shots: page.shots; onChosen: i => page.screenshots(page.shots, i) }
    }
    }

    IconButton {
        anchors { left: parent.left; top: parent.top; margins: Theme.edge }
        icon: Icons.back
        size: 44
        tip: ""
        onClicked: page.close()
    }

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Escape || event.key === Qt.Key_Back) close()
        else if (event.key === Qt.Key_F13) toggleFavorite()
        else if (event.key === Qt.Key_Menu) menu(gameId, more, 0, more.height + 8)
        else if (event.key === Qt.Key_F14 || event.key === Qt.Key_F15 || event.key === Qt.Key_F16) { /* not here */ }
        else { event.accepted = Nav.move(page, event.key); return }
        event.accepted = true
    }
}
