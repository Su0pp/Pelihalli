import QtQuick

// The library as a list: to tick the games of a collection, or to choose the one another game
// is a copy of.
Dialog {
    id: root
    property string collectionId
    property string game      // set when choosing its other copy
    property var before: []   // what was in the collection
    property var picked: ({}) // id → true
    readonly property bool one: game !== ""
    readonly property var added: Object.keys(picked).filter(id => picked[id] && !before.includes(id))
    readonly property var dropped: before.filter(id => !picked[id])
    signal merged(string id)
    width: Math.min(680, maxWidth)
    title: one ? qsTr("Which one is the same game?") : (Library.collections.list.find(c => c.id === collectionId) ?? {}).name ?? ""
    initial: search

    function fill(id) {
        collectionId = id; game = ""; search.text = ""
        before = Library.collections.games(id)
        const p = {}; for (const g of before) p[g] = true
        picked = p
        list.currentIndex = 0
        open()
    }
    function mergeFor(id) { game = id; collectionId = ""; before = []; picked = {}; search.text = ""; list.currentIndex = 0; open() }
    function press(id) {
        if (!one) { const p = Object.assign({}, picked); p[id] = !p[id]; picked = p; return }
        Library.mergeWith(game, id)
        close()
        merged(game)
    }

    GameFilter { id: filter; sourceModel: Library.games; order: "name"; search: search.text }

    Text {
        width: parent.width
        visible: root.one
        text: qsTr("“%1” and the one you choose become one entry, with the playtime of both. You can take them apart again.").arg(Library.get(root.game).name ?? "")
        color: Theme.textMuted
        wrapMode: Text.Wrap
        font { family: Theme.font; pixelSize: Theme.textBody }
    }
    TextEntry { id: search; width: parent.width; icon: Icons.search; placeholder: qsTr("Search"); onAccepted: if (list.count) list.forceActiveFocus() }
    ListView {
        id: list
        property bool navigable: count > 0
        property Item navItem: currentItem
        width: parent.width
        height: Math.min(460, root.maxHeight - (root.one ? 290 : 220))
        clip: true
        model: filter
        spacing: 4
        boundsBehavior: Flickable.StopAtBounds
        highlightMoveDuration: 120
        activeFocusOnTab: true
        WheelScroll { flickable: list }
        Keys.onPressed: event => {
            const page = Math.max(1, Math.floor(height / 60) - 1)
            let to = currentIndex
            if (event.key === Qt.Key_Up) to -= 1
            else if (event.key === Qt.Key_Down) to += 1
            else if (event.key === Qt.Key_PageUp) to = Math.max(0, to - page)
            else if (event.key === Qt.Key_PageDown) to = Math.min(count - 1, to + page)
            else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                if (!event.isAutoRepeat && currentItem) root.press(currentItem.gameId)
                event.accepted = true
                return
            }
            event.accepted = to !== currentIndex && to >= 0 && to < count || event.isAutoRepeat
            if (to >= 0 && to < count) currentIndex = to
        }
        delegate: Rectangle {
            id: row
            required property int index
            required property string gameId
            required property string gameName
            required property string gameSource
            required property string cover
            required property double playtime
            required property int copies
            readonly property bool on: !!root.picked[gameId]
            readonly property bool current: ListView.isCurrentItem && list.activeFocus && Input.device !== "mouse"
            readonly property bool itself: root.one && Library.leadOf(root.game) === gameId
            width: list.width
            height: 60
            radius: Theme.radiusMedium
            opacity: itself ? 0.4 : 1
            color: current ? Theme.primaryContainer : ma.containsMouse && !itself ? Theme.surfaceHighest : "transparent"
            Rectangle {
                id: box
                anchors { left: parent.left; leftMargin: 16; verticalCenter: parent.verticalCenter }
                visible: !root.one
                width: visible ? 24 : 0; height: 24; radius: 8
                color: row.on ? Theme.blue : "transparent"
                border { width: row.on ? 0 : 2; color: Theme.textMuted }
                Icon { anchors.centerIn: parent; path: Icons.check; size: 18; color: Theme.primaryText; visible: row.on }
            }
            Rectangle {
                id: thumb
                anchors { left: box.right; leftMargin: root.one ? 0 : 14; verticalCenter: parent.verticalCenter }
                width: 32; height: 48; radius: 6
                color: Theme.surfaceHighest
                Image { anchors.fill: parent; source: row.cover ? Theme.art(row.cover, 6) : ""; sourceSize: Qt.size(64, 96); asynchronous: true }
            }
            Column {
                anchors { left: thumb.right; leftMargin: 14; right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
                spacing: 2
                Text { width: parent.width; text: row.gameName; color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                Text { width: parent.width; text: [Theme.sourceName(row.gameSource) + (row.copies > 1 ? qsTr(" and %1 more").arg(row.copies - 1) : ""), Theme.duration(row.playtime)].join("  ·  "); color: Theme.textMuted; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textSmall } }
            }
            MouseArea { id: ma; anchors.fill: parent; enabled: !row.itself; hoverEnabled: Input.device === "mouse"; cursorShape: Qt.PointingHandCursor; onClicked: { list.currentIndex = row.index; root.press(row.gameId) } }
        }
        Text { anchors.centerIn: parent; visible: list.count === 0; text: qsTr("Nothing found"); color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textBody } }
    }
    Item {
        width: parent.width
        height: 40
        Text {
            anchors.verticalCenter: parent.verticalCenter
            visible: !root.one
            readonly property int count: Object.keys(root.picked).filter(id => root.picked[id]).length
            text: count === 1 ? qsTr("1 game") : qsTr("%1 games").arg(count)
            color: Theme.textMuted
            font { family: Theme.font; pixelSize: Theme.textBody }
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            Button { kind: "text"; text: qsTr("Cancel"); onClicked: root.close() }
            Button {
                visible: !root.one
                kind: "filled"
                icon: Icons.check
                text: qsTr("Save")
                enabled: root.added.length + root.dropped.length > 0
                onClicked: {
                    if (root.dropped.length) Library.collections.put(root.collectionId, root.dropped, false)
                    if (root.added.length) Library.collections.put(root.collectionId, root.added, true)
                    root.close()
                }
            }
        }
    }
}
