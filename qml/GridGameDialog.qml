import QtQuick

// Which of SteamGridDB's games the pictures in the artwork window come from. It lists
// editions and remasters separately, and the automatic choice can only be one of them.
Dialog {
    id: root
    property string gameId
    readonly property var online: Library.online
    readonly property var game: Library.get(gameId, Library.revision)
    readonly property var list: online.gridGames.list ?? []
    signal chosen()
    width: 600
    title: qsTr("Which game on SteamGridDB?")
    initial: words

    function ask(id) { gameId = id; words.text = Library.get(id).name ?? ""; online.searchGridGames(words.text); open() }
    function use(entry) { online.setGridGame(gameId, entry.id, entry.name); close(); chosen() }

    TextEntry { id: words; width: parent.width; icon: Icons.search; placeholder: qsTr("Name"); onAccepted: root.online.searchGridGames(text) }
    Flickable {
        id: scroller
        width: parent.width
        height: Math.min(400, root.maxHeight - 240)
        contentHeight: rows.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        WheelScroll { flickable: scroller }
        Column {
            id: rows
            width: parent.width
            spacing: 4
            Repeater {
                model: [{ id: "", name: qsTr("Automatic"), about: qsTr("By its Steam entry, or its name") }].concat(root.list)
                Rectangle {
                    id: row
                    required property var modelData
                    readonly property bool current: activeFocus && Input.device !== "mouse"
                    readonly property bool inUse: (root.game.gridId ?? "") === modelData.id
                    property bool navigable: true
                    width: rows.width
                    height: 56
                    radius: Theme.radiusMedium
                    color: current ? Theme.primaryContainer : ma.containsMouse ? Theme.surfaceHighest : "transparent"
                    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) root.use(modelData) }
                    Keys.onEnterPressed: root.use(modelData)
                    Column {
                        anchors { left: parent.left; leftMargin: 16; right: tick.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                        Text { width: parent.width; text: row.modelData.name; color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                        Text { width: parent.width; visible: text !== ""; text: row.modelData.about; color: Theme.textMuted; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textSmall } }
                    }
                    Icon { id: tick; anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter } path: Icons.check; size: 20; color: Theme.blue; visible: row.inUse }
                    MouseArea { id: ma; anchors.fill: parent; hoverEnabled: Input.device === "mouse"; cursorShape: Qt.PointingHandCursor; onClicked: root.use(row.modelData) }
                }
            }
            Text {
                width: parent.width
                topPadding: 24
                horizontalAlignment: Text.AlignHCenter
                visible: root.list.length === 0
                text: ({ loading: qsTr("Searching…"), failed: qsTr("The search didn't work. Try again later."), ready: qsTr("Nothing found") })[root.online.gridGames.state] ?? ""
                color: Theme.textMuted
                font { family: Theme.font; pixelSize: Theme.textBody }
            }
        }
    }
    Button { anchors.right: parent.right; kind: "text"; text: qsTr("Cancel"); onClicked: root.close() }
}
