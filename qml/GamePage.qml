import QtQuick
import QtQuick.Window

// One game: its artwork across the top, play, and its numbers.
Rectangle {
    id: page
    property string gameId
    // Follows the library, so playtime and state are live
    readonly property var game: gameId === "" ? ({}) : Library.get(gameId, Library.revision)
    readonly property bool shown: gameId !== ""
    readonly property bool own: game.source === "own"
    // Soundtracks and Proton itself have nothing to start: their button opens the folder
    readonly property bool opens: !!game.installed && !game.startable
    readonly property string state_: game.state ?? ""
    signal closed(string id)
    signal play(string id)
    signal menu(string id, Item item, real x, real y)

    function show(id) { gameId = id; playButton.forceActiveFocus(Qt.TabFocusReason) }
    function toggleFavorite() { Library.setFavorite(gameId, !game.favorite) }
    function close() { const id = gameId; gameId = ""; closed(id) }
    onGameChanged: if (shown && game.id === undefined) close() // removed meanwhile

    color: Theme.bg
    visible: opacity > 0
    enabled: shown
    opacity: shown ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: Theme.fast } }

    MouseArea { anchors.fill: parent; hoverEnabled: true; onWheel: {} } // nothing reaches the grid below

    Item {
        id: top
        anchors { top: parent.top; left: parent.left; right: parent.right }
        height: Math.max(300, page.height * 0.58)

        // Without a hero picture: the game's colour and a big shape
        Rectangle {
            anchors.fill: parent
            visible: hero.status !== Image.Ready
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
        Image {
            id: hero
            anchors.fill: parent
            source: page.shown ? Theme.art(page.game.hero, 0) : ""
            sourceSize: Qt.size(Math.round(width * Screen.devicePixelRatio), Math.round(height * Screen.devicePixelRatio))
            opacity: status === Image.Ready ? 1 : 0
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
            source: page.shown && page.game.logo ? "file://" + encodeURI(page.game.logo).replace(/#/g, "%23").replace(/\?/g, "%3F") : ""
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

    IconButton {
        anchors { left: parent.left; top: parent.top; margins: Theme.edge }
        icon: Icons.back
        size: 44
        tip: ""
        onClicked: page.close()
    }

    Column {
        anchors { top: top.bottom; topMargin: 8; left: parent.left; leftMargin: 56; right: parent.right; rightMargin: 56 }
        spacing: 24
        Row {
            spacing: 12
            Button {
                id: playButton
                kind: "filled"
                large: true
                accent: page.state_ === "running" || page.state_ === "stopping" ? (page.own ? Theme.red : Theme.green) : Theme.blue
                icon: page.state_ !== "" ? (page.own ? Icons.stop : Icons.controller) : page.opens ? Icons.folder : page.game.installed ? Icons.play : Icons.download
                text: page.state_ === "starting" ? qsTr("Starting…")
                    : page.state_ === "stopping" ? qsTr("Force stop")
                    : page.state_ === "running" ? (page.own ? qsTr("Stop") : qsTr("Playing now"))
                    : page.opens ? qsTr("Open folder") : page.game.installed ? (page.game.kind === "tool" ? qsTr("Start") : qsTr("Play")) : qsTr("Install in Steam")
                onClicked: {
                    if (page.opens) Library.openFolder(page.gameId)
                    else if (page.state_ === "") page.play(page.gameId)
                    else if (page.own) Library.stop(page.gameId)
                }
            }
            IconButton {
                size: 56
                iconSize: 24
                checked: !!page.game.favorite
                icon: page.game.favorite ? Icons.star : Icons.starOutline
                tip: page.game.favorite ? qsTr("Remove from favourites") : qsTr("Add to favourites")
                onClicked: Library.setFavorite(page.gameId, !page.game.favorite)
            }
            IconButton {
                id: more
                size: 56
                iconSize: 24
                icon: Icons.dots
                tip: qsTr("More")
                onClicked: page.menu(page.gameId, more, 0, more.height + 8)
            }
        }
        Flow {
            width: parent.width
            spacing: 10
            StatChip { visible: page.game.kind === "game" || (page.game.playtime ?? 0) > 0; icon: Icons.clock; label: qsTr("Playtime"); value: Theme.duration(page.game.playtime ?? 0) }
            StatChip { visible: page.game.kind === "game" || (page.game.lastPlayed ?? 0) > 0; icon: Icons.calendar; label: qsTr("Last played"); value: Theme.when(page.game.lastPlayed ?? 0) }
            StatChip { visible: (page.game.size ?? 0) > 0; icon: Icons.disk; label: qsTr("Size"); value: Qt.locale().formattedDataSize(page.game.size ?? 0) }
            StatChip { icon: page.own ? Icons.controller : Icons.steam; label: qsTr("From"); value: page.own ? qsTr("My own") : qsTr("Steam") }
            StatChip { visible: !!page.game.windows; icon: Icons.proton; label: qsTr("Runs with"); value: Proton.nameOf(page.game.proton || Settings.defaultProton) }
        }
        Text {
            width: parent.width
            visible: page.own
            text: page.game.path ?? ""
            color: Theme.textFaint
            elide: Text.ElideMiddle
            font { family: Theme.font; pixelSize: Theme.textSmall }
        }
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
