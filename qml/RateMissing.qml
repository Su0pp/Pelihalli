import QtQuick

// Why a game's sessions have no frame rate, and what to press for it.
Column {
    id: root
    property string gameId
    property var report: ({}) // the newest one
    readonly property var game: gameId === "" ? ({}) : Library.get(gameId, Library.revision)
    readonly property var lines: Library.steamLines
    readonly property bool steam: game.source === "steam"
    readonly property var line: steam ? lines.state(gameId, lines.revision) : ({})
    readonly property bool measured: report.setup?.measured === true // MangoHud was told to write it down
    readonly property string why: !Library.performance.canMeasure ? "program" : !Settings.overlay || !Settings.overlayFps ? "off"
        : measured ? "silent" : steam && !lines.works ? "copy" : steam && !line.set ? "steam" : steam && line.waiting ? "waiting" : steam ? "ready"
        : Theme.isLauncher(game.source ?? "") ? "launcher" : game.emulated ? "emulator" : "next"
    signal copied()
    spacing: 12
    Component.onCompleted: if (steam) lines.look()
    Text {
        width: parent.width
        wrapMode: Text.Wrap
        text: ({
            program: qsTr("There's no frame rate, as MangoHud isn't installed. It does the measuring."),
            off: qsTr("There's no frame rate, as measuring it is off."),
            silent: qsTr("MangoHud was told to measure this game, but wrote nothing. It doesn't work inside Gamescope, and not with every game. If its number didn't show in the corner either, this is one of those."),
            steam: qsTr("There's no frame rate, as Steam starts this game itself. The measuring has to be in the game's launch options there, and isn't yet."),
            copy: qsTr("There's no frame rate, as Steam starts this game itself. Copy this into the game's launch options there."),
            waiting: lines.open ? qsTr("The measuring goes into the game's launch options once Steam is closed, as Steam only takes them then.") : qsTr("The measuring is being put into the game's launch options in Steam."),
            ready: qsTr("There's no frame rate for this session. The game's launch options in Steam have the measuring now, so the next one will."),
            launcher: qsTr("There's no frame rate, as this game is started by its launcher."),
            emulator: qsTr("There's no frame rate for this session. Emulators that are Flatpaks can't be measured."),
            next: qsTr("There's no frame rate for this session. It's measured from the game's next start on.")
        })[root.why]
        color: Theme.textMuted
        font { family: Theme.font; pixelSize: Theme.textBody }
    }
    Flow {
        width: parent.width
        spacing: 8
        visible: ["off", "steam", "copy"].includes(root.why) || (root.why === "waiting" && root.lines.open)
        Button { visible: root.why === "off"; kind: "filled"; icon: Icons.check; text: qsTr("Measure the frame rate"); onClicked: { Settings.overlay = true; Settings.overlayFps = true } }
        Button { visible: root.why === "steam"; kind: "filled"; icon: Icons.steam; text: qsTr("Set it for this game"); onClicked: root.lines.set(root.gameId, true) }
        Button { visible: root.why === "steam"; icon: Icons.steam; text: qsTr("For all of Steam's games"); onClicked: root.lines.all = true }
        Button { visible: root.why === "copy"; kind: "filled"; icon: Icons.copy; text: qsTr("Copy"); onClicked: { Library.copyText(Library.performance.forSteam); root.copied() } }
        Button { visible: root.why === "waiting" && root.lines.open; kind: "filled"; icon: Icons.restart; enabled: !root.lines.restarting; text: root.lines.restarting ? qsTr("Restarting Steam…") : qsTr("Restart Steam now"); onClicked: root.lines.restartSteam() }
    }
}
