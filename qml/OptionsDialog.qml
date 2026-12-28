import QtQuick

// How a game is started: the switches, and launch options written as in Steam. For Steam's own
// games they're put together as text to paste there, as only Steam can start those.
Dialog {
    id: root
    property string gameId
    readonly property var game: Library.get(gameId, Library.revision)
    readonly property bool steam: game.source === "steam"
    readonly property string forSteam: steam ? Library.steamOptions(gameId, Library.revision) : ""
    property var programs: []
    signal copied()
    width: 720
    title: qsTr("Launch options")
    function edit(id) { gameId = id; programs = Library.stores.programs(id); options.text = Library.get(id).options ?? ""; scroller.contentY = 0; open() }
    function save() { if (!steam) Library.setOptions(gameId, options.text); close() }
    // Switches count at once, so only the text can still be lost
    onClosed: if (!steam && gameId !== "" && options.text !== (game.options ?? "")) Library.setOptions(gameId, options.text)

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
                visible: !root.steam
                Text { text: qsTr("Your own"); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                Text {
                    width: parent.width
                    text: qsTr("“%command%” stands for the game itself: what comes before it wraps the game or sets variables, and what comes after goes to the game.")
                    color: Theme.textMuted
                    wrapMode: Text.Wrap
                    font { family: Theme.font; pixelSize: Theme.textSmall }
                }
                TextEntry { id: options; width: parent.width; placeholder: "PROTON_ENABLE_WAYLAND=1 %command% -fullscreen"; onAccepted: root.save() }
            }
            Column {
                width: parent.width
                spacing: 10
                visible: root.steam
                Text { text: qsTr("For Steam"); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                Text {
                    width: parent.width
                    text: qsTr("Steam starts this game, so it needs these in its own launch options. Copy them, open the game's properties there and paste them under General.") + (Library.display.works ? " " + qsTr("Resolution and refresh rates aren't among them, as Pelihalli changes those itself while it's open.") : "")
                    color: Theme.textMuted
                    wrapMode: Text.Wrap
                    font { family: Theme.font; pixelSize: Theme.textSmall }
                }
                Rectangle {
                    width: parent.width
                    height: line.implicitHeight + 28
                    radius: Theme.radiusMedium
                    color: Theme.bg
                    border { width: 1; color: Theme.outline }
                    Text {
                        id: line
                        anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; margins: 16 }
                        text: root.forSteam || qsTr("Nothing is switched on")
                        color: root.forSteam ? Theme.text : Theme.textMuted
                        wrapMode: Text.WrapAnywhere
                        font { family: Theme.font; pixelSize: Theme.textBody }
                    }
                }
                Row {
                    spacing: 8
                    Button { icon: Icons.copy; text: qsTr("Copy"); enabled: root.forSteam !== ""; onClicked: { Library.copyText(root.forSteam); root.copied() } }
                    Button { icon: Icons.steam; text: qsTr("Open its properties"); onClicked: Qt.openUrlExternally("steam://gameproperties/" + root.game.sourceId) }
                }
            }
        }
    }
    Row {
        anchors.right: parent.right
        Button { kind: "filled"; text: qsTr("Done"); onClicked: root.save() }
    }
}
