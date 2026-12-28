import QtQuick

// Finds games for the wishlist, in Steam's store.
Dialog {
    id: root
    readonly property var online: Library.online
    readonly property var found: (online.matches.list ?? []).filter(m => m.ref.startsWith("steam:"))
    property var added: ({})
    width: 640
    title: qsTr("Add to the wishlist")
    initial: words

    function ask() { words.text = ""; added = {}; online.searchMatches(""); open() }
    function use(m) { if (added[m.ref]) return; Library.deals.add(m.ref, m.name, m.thumb); added = Object.assign({ [m.ref]: true }, added) }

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
                model: root.found
                Rectangle {
                    id: row
                    required property var modelData
                    readonly property bool current: activeFocus && Input.device !== "mouse"
                    readonly property bool there: !!root.added[modelData.ref]
                    property bool navigable: true
                    width: rows.width
                    height: 60
                    radius: Theme.radiusMedium
                    color: current ? Theme.primaryContainer : ma.containsMouse ? Theme.surfaceHighest : "transparent"
                    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) root.use(modelData) }
                    Keys.onEnterPressed: root.use(modelData)
                    NetImage { id: thumb; x: 8; anchors.verticalCenter: parent.verticalCenter; width: 92; height: 44; radius: 8; source: row.modelData.thumb }
                    Text { anchors { left: thumb.right; leftMargin: 14; right: sign.left; rightMargin: 12; verticalCenter: parent.verticalCenter } text: row.modelData.name; textFormat: Text.PlainText; color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                    Icon { id: sign; anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter } path: row.there ? Icons.check : Icons.plus; size: 20; color: row.there ? Theme.green : Theme.textDim }
                    MouseArea { id: ma; anchors.fill: parent; hoverEnabled: Input.device === "mouse"; cursorShape: Qt.PointingHandCursor; onClicked: root.use(row.modelData) }
                }
            }
            Text {
                width: parent.width
                topPadding: 24
                horizontalAlignment: Text.AlignHCenter
                visible: root.found.length === 0
                text: ({ loading: qsTr("Searching…"), failed: qsTr("The search didn't work. Try again later."), ready: qsTr("Nothing found") })[root.online.matches.state] ?? qsTr("Type a name, then press Enter")
                color: Theme.textMuted
                font { family: Theme.font; pixelSize: Theme.textBody }
            }
        }
    }
    Row { anchors.right: parent.right; Button { kind: "filled"; text: qsTr("Done"); onClicked: root.close() } }
}
