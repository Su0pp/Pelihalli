import QtQuick

// Says which game one of your own is, for its info and pictures.
Dialog {
    id: root
    property string gameId
    readonly property var online: Library.online
    width: 640
    title: qsTr("Which game is this?")
    initial: words

    function ask(id) { gameId = id; words.text = Library.get(id).name ?? ""; online.searchMatches(words.text); open() }
    function use(ref) { online.setMatch(gameId, ref); close() }

    TextEntry { id: words; width: parent.width; icon: Icons.search; placeholder: qsTr("Name"); onAccepted: root.online.searchMatches(text) }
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
                model: root.online.matches.list ?? []
                Rectangle {
                    id: row
                    required property var modelData
                    readonly property bool current: activeFocus && Input.device !== "mouse"
                    property bool navigable: true
                    width: rows.width
                    height: 60
                    radius: Theme.radiusMedium
                    color: current ? Theme.primaryContainer : ma.containsMouse ? Theme.surfaceHighest : "transparent"
                    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) root.use(modelData.ref) }
                    Keys.onEnterPressed: root.use(modelData.ref)
                    NetImage { id: thumb; x: 8; anchors.verticalCenter: parent.verticalCenter; width: 92; height: 44; radius: 8; source: row.modelData.thumb }
                    Column {
                        anchors { left: thumb.right; leftMargin: 14; right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                        Text { width: parent.width; text: row.modelData.name; color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                        Text { width: parent.width; text: row.modelData.about; color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
                    }
                    MouseArea { id: ma; anchors.fill: parent; hoverEnabled: Input.device === "mouse"; cursorShape: Qt.PointingHandCursor; onClicked: root.use(row.modelData.ref) }
                }
            }
            Text {
                width: parent.width
                topPadding: 24
                horizontalAlignment: Text.AlignHCenter
                visible: (root.online.matches.list ?? []).length === 0
                text: ({ loading: qsTr("Searching…"), failed: qsTr("The search didn't work. Try again later."), ready: qsTr("Nothing found") })[root.online.matches.state] ?? ""
                color: Theme.textMuted
                font { family: Theme.font; pixelSize: Theme.textBody }
            }
        }
    }
    Row {
        anchors.right: parent.right
        spacing: 8
        Button { kind: "text"; text: qsTr("Cancel"); onClicked: root.close() }
        Button { text: qsTr("None of these"); onClicked: root.use("none") }
    }
}
