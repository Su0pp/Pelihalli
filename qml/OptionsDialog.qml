import QtQuick

// How a game is started: the switches, and launch options written as in Steam. Steam's own games are
// only started by Steam, so theirs are set there.
Dialog {
    id: root
    property string gameId
    readonly property var game: Library.get(gameId, Library.revision)
    readonly property bool steam: game.source === "steam"
    readonly property var lines: Library.steamLines
    readonly property var there: steam ? lines.state(gameId, lines.revision) : ({})
    readonly property string forSteam: there.line ?? ""
    property var programs: []
    signal copied()
    signal troubled(string id)
    width: Math.min(720, maxWidth)
    title: qsTr("Launch options")
    function edit(id) { gameId = id; programs = Library.stores.programs(id); if (steam) lines.look(); options.text = (steam ? there.own : Library.get(id).options) ?? ""; scroller.contentY = 0; open() }
    function keep() {
        if (gameId === "") return
        if (steam) lines.setOwn(gameId, options.text)
        else if (options.text !== (game.options ?? "")) Library.setOptions(gameId, options.text)
    }
    // Switches count at once, so only the text can still be lost
    onClosed: keep()
    Timer { id: typed; interval: 400; onTriggered: root.keep() } // the line below shows it

    Flickable {
        id: scroller
        width: parent.width
        height: Math.min(content.implicitHeight, root.maxHeight - 170)
        contentHeight: content.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        WheelScroll { flickable: scroller }
        Column {
            id: content
            x: 4
            width: parent.width - 8
            topPadding: 4
            bottomPadding: 4
            spacing: Theme.edge
            // For stores that only give out files
            Row {
                width: parent.width
                spacing: 16
                visible: root.programs.length > 1
                Column {
                    width: parent.width - which.width - 16
                    spacing: 2
                    Text { text: qsTr("Program"); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                    Text { width: parent.width; text: qsTr("What Play starts. Choose another if this isn't the game itself."); color: Theme.textMuted; wrapMode: Text.Wrap; font { family: Theme.font; pixelSize: Theme.textSmall } }
                }
                Picker {
                    id: which
                    options: root.programs
                    current: { Library.revision; return Library.stores.program(root.gameId) || (root.programs[0]?.value ?? "") }
                    onPicked: v => Library.stores.setProgram(root.gameId, v)
                }
            }
            Rectangle { width: parent.width; height: 1; color: Theme.outline; visible: root.programs.length > 1 }
            ExtrasRows { width: parent.width; gameId: root.gameId || "-" }
            Rectangle { width: parent.width; height: 1; color: Theme.outline }
            Column {
                width: parent.width
                spacing: 10
                Text { text: qsTr("Your own"); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                Text {
                    width: parent.width
                    text: qsTr("“%command%” stands for the game itself: what comes before it wraps the game or sets variables, and what comes after goes to the game.")
                    color: Theme.textMuted
                    wrapMode: Text.Wrap
                    font { family: Theme.font; pixelSize: Theme.textSmall }
                }
                TextEntry { id: options; width: parent.width; placeholder: "PROTON_ENABLE_WAYLAND=1 %command% -fullscreen"; onEdited: if (root.steam) typed.restart(); onAccepted: { if (root.steam) root.keep(); else root.close() } }
            }
            Column {
                width: parent.width
                spacing: 10
                visible: root.steam
                Text { text: qsTr("In Steam"); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                Text {
                    width: parent.width
                    text: (!root.lines.works ? qsTr("Steam starts this game, so it needs these in its own launch options. Copy them, open the game's properties there and paste them under General.")
                         : root.there.waiting && root.lines.open ? qsTr("Steam only takes these while it's closed, so they're set once you close it.")
                         : root.there.set ? qsTr("Steam has these. When you change a switch here, they change there too.")
                         : qsTr("Steam starts this game, so it needs these in its own launch options. Pelihalli can set them there, and keep them the same as the switches.")) + (Library.display.works ? " " + qsTr("Resolution and refresh rates aren't among them, as Pelihalli changes those itself while it's open.") : "")
                    color: Theme.textMuted
                    wrapMode: Text.Wrap
                    font { family: Theme.font; pixelSize: Theme.textSmall }
                }
                Rectangle {
                    width: parent.width
                    height: line.implicitHeight + 28
                    radius: Theme.radiusMedium
                    color: Theme.bg
                    border { width: 1; color: root.there.set && !root.there.waiting ? Theme.green : Theme.outline }
                    Text {
                        id: line
                        anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; margins: 16 }
                        text: root.forSteam || qsTr("Nothing is switched on")
                        color: root.forSteam ? Theme.text : Theme.textMuted
                        wrapMode: Text.WrapAnywhere
                        font { family: Theme.font; pixelSize: Theme.textBody }
                    }
                }
                Flow {
                    width: parent.width
                    spacing: 8
                    Button { visible: root.lines.works && !root.there.set; kind: "filled"; icon: Icons.steam; text: qsTr("Set in Steam"); enabled: root.forSteam !== ""; onClicked: { root.keep(); root.lines.set(root.gameId, true); if (restart.visible) restart.forceActiveFocus(Qt.TabFocusReason) } }
                    Button { id: restart; visible: root.lines.works && !!root.there.waiting && root.lines.open; kind: "filled"; icon: Icons.restart; text: root.lines.restarting ? qsTr("Restarting Steam…") : qsTr("Restart Steam now"); opacity: root.lines.restarting ? 0.5 : 1; onClicked: { root.keep(); root.lines.restartSteam() } }
                    Button { visible: root.lines.works && !!root.there.asked; icon: Icons.close; text: qsTr("Take the switches out"); onClicked: root.lines.set(root.gameId, false) }
                    Button { icon: Icons.copy; text: qsTr("Copy"); enabled: root.forSteam !== ""; onClicked: { Library.copyText(root.forSteam); root.copied() } }
                    Button { icon: Icons.steam; text: qsTr("Open its properties"); onClicked: Qt.openUrlExternally("steam://gameproperties/" + root.game.sourceId) }
                }
            }
        }
    }
    Item {
        width: parent.width
        height: done.height
        Button { visible: !!root.game.installed; kind: "text"; icon: Icons.wrench; text: qsTr("It doesn't start"); onClicked: { root.close(); root.troubled(root.gameId) } }
        Button { id: done; anchors.right: parent.right; kind: "filled"; text: qsTr("Done"); onClicked: root.close() }
    }
}
