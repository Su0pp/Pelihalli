import QtQuick

// Games other launchers have installed, to tick and add.
Dialog {
    id: root
    property var picker // Main's FilePicker
    property var list: []
    property var picked: ({}) // key → true
    readonly property int count: list.filter(g => picked[g.key]).length
    readonly property int possible: list.filter(g => !g.problem).length
    width: Math.min(680, maxWidth)
    title: qsTr("Games from other launchers")
    initial: list.length ? null : closeButton

    function ask() { list = Library.findInstalled(); pickAll(true); open() }
    function pickAll(on) { const p = {}; if (on) for (const g of list) if (!g.problem) p[g.key] = true; picked = p }
    function place(g) {
        picker.pickFolder(qsTr("The folder %1 is in").arg(g.name), Library.stores.defaultFolder(), p => {
            Library.placeFound(g.key, p)
            list = Library.findInstalled()
            pickAll(true)
        })
    }
    function toggle(key) { const p = Object.assign({}, picked); p[key] = !p[key]; picked = p }

    Text {
        width: parent.width
        text: root.list.length === 0 ? qsTr("Nothing new was found in Epic's new launcher, Heroic, Legendary, Rare, Lutris or Bottles.")
            : qsTr("The games stay where they are. Windows games go on using the Windows folder they have, so their saves and settings are there too. It's best to update a game from one launcher only.")
        color: Theme.textMuted
        wrapMode: Text.Wrap
        font { family: Theme.font; pixelSize: Theme.textBody }
    }
    Flickable {
        id: scroller
        visible: root.list.length > 0
        width: parent.width
        height: Math.min(rows.implicitHeight, 440, root.maxHeight - 260)
        contentHeight: rows.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        WheelScroll { flickable: scroller }
        Column {
            id: rows
            width: parent.width
            spacing: 4
            Repeater {
                model: root.list
                Rectangle {
                    id: row
                    required property var modelData
                    readonly property bool possible: !modelData.problem
                    readonly property bool lost: !!modelData.lost
                    readonly property bool on: !!root.picked[modelData.key]
                    readonly property bool current: activeFocus && Input.device !== "mouse"
                    property bool navigable: true
                    width: rows.width
                    height: 60
                    radius: Theme.radiusMedium
                    color: current ? Theme.primaryContainer : ma.containsMouse && (possible || lost) ? Theme.surfaceHighest : "transparent"
                    function press() { if (lost) root.place(modelData); else if (possible) root.toggle(modelData.key) }
                    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) press() }
                    Keys.onEnterPressed: press()
                    Keys.onSpacePressed: event => { if (!event.isAutoRepeat) press() }
                    Rectangle {
                        id: box
                        anchors { left: parent.left; leftMargin: 16; verticalCenter: parent.verticalCenter }
                        width: 24; height: 24; radius: 8
                        opacity: row.possible ? 1 : 0.38
                        visible: !row.lost
                        color: row.on ? Theme.blue : "transparent"
                        border { width: row.on ? 0 : 2; color: Theme.textMuted }
                        Icon { anchors.centerIn: parent; path: Icons.check; size: 18; color: Theme.primaryText; visible: row.on }
                    }
                    Icon { anchors.centerIn: box; visible: row.lost; path: Icons.disk; size: 22; color: Theme.yellow }
                    Column {
                        anchors { left: box.right; leftMargin: 16; right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
                        spacing: 2
                        Text { width: parent.width; text: row.modelData.name; color: row.possible ? Theme.text : Theme.textMuted; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                        Text {
                            width: parent.width
                            text: [row.modelData.launcher, row.modelData.source === "own" ? "" : Theme.isLauncher(row.modelData.source) ? qsTr("with its games") : Theme.sourceName(row.modelData.source),
                                   row.modelData.problem ? row.modelData.problem : row.modelData.windows && !row.modelData.keeps ? qsTr("gets a new Windows folder") : row.modelData.path].filter(t => t).join("  ·  ")
                            color: row.modelData.problem ? Theme.yellow : Theme.textMuted
                            elide: Text.ElideMiddle
                            font { family: Theme.font; pixelSize: Theme.textSmall }
                        }
                    }
                    MouseArea { id: ma; anchors.fill: parent; hoverEnabled: Input.device === "mouse"; cursorShape: Qt.PointingHandCursor; onClicked: row.press() }
                }
            }
        }
    }
    Row {
        anchors.right: parent.right
        spacing: 8
        Button { visible: root.possible > 1; kind: "text"; text: root.count === root.possible ? qsTr("Pick none") : qsTr("Pick all"); onClicked: root.pickAll(root.count !== root.possible) }
        Button { id: closeButton; kind: "text"; text: root.list.length ? qsTr("Cancel") : qsTr("Close"); onClicked: root.close() }
        Button {
            visible: root.list.length > 0
            kind: "filled"
            icon: Icons.plus
            text: root.count === 1 ? qsTr("Add 1 game") : qsTr("Add %1 games").arg(root.count)
            enabled: root.count > 0
            onClicked: { const keys = root.list.filter(g => root.picked[g.key]).map(g => g.key); root.close(); Library.importFound(keys) }
        }
    }
}
