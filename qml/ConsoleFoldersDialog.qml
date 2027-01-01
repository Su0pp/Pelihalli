import QtQuick

// Folders of games for emulators, to look through and add. What the emulators themselves were
// told about is offered at once; others are chosen.
Dialog {
    id: root
    property var picker // Main's FilePicker
    property var list: [] // [{ path, console, count, on }]
    readonly property var chosen: list.filter(f => f.on && f.console !== "")
    readonly property int games: chosen.reduce((n, f) => n + f.count, 0)
    readonly property var consoles: [{ label: qsTr("Several consoles"), value: "several" }].concat(Library.emulators.consoleList().map(c => ({ label: c.name, value: c.id })))
    signal added(int games)
    width: Math.min(760, maxWidth)
    title: qsTr("Games for emulators")
    initial: browse

    function ask() { list = Library.emulators.suggestions().map(f => Object.assign({ on: true }, f)); open() }
    function choose() {
        picker.pickFolder(qsTr("Folder of games"), list.length ? FileBrowser.parentOf(list[list.length - 1].path) : FileBrowser.home(), p => {
            const found = Library.emulators.look(p).map(f => Object.assign({ on: true }, f))
            list = list.filter(f => !found.some(n => n.path === f.path)).concat(found)
        })
    }
    function change(path, what) { list = list.map(f => f.path === path ? Object.assign({}, f, what) : f) }

    Text {
        width: parent.width
        text: root.list.length === 0 ? qsTr("Choose a folder with games for a console, or one that holds a folder for each console. They're only read, and stay where they are.")
            : qsTr("Check that the consoles are right. The games stay where they are.")
        color: Theme.textMuted
        wrapMode: Text.Wrap
        font { family: Theme.font; pixelSize: Theme.textBody }
    }
    Flickable {
        id: scroller
        visible: root.list.length > 0
        width: parent.width
        height: Math.min(rows.implicitHeight, 420, root.maxHeight - 260)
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
                Item {
                    id: row
                    required property var modelData
                    readonly property bool known: modelData.console !== ""
                    width: rows.width
                    height: 60
                    Rectangle {
                        id: area
                        property bool navigable: true
                        readonly property bool current: activeFocus && Input.device !== "mouse"
                        anchors { left: parent.left; right: consolePicker.left; rightMargin: 8 }
                        height: parent.height
                        radius: Theme.radiusMedium
                        color: current ? Theme.primaryContainer : ma.containsMouse ? Theme.surfaceHighest : "transparent"
                        function press() { if (row.known) root.change(row.modelData.path, { on: !row.modelData.on }) }
                        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) press() }
                        Keys.onEnterPressed: press()
                        Keys.onSpacePressed: event => { if (!event.isAutoRepeat) press() }
                        Rectangle {
                            id: box
                            readonly property bool on: row.known && row.modelData.on
                            anchors { left: parent.left; leftMargin: 16; verticalCenter: parent.verticalCenter }
                            width: 24; height: 24; radius: 8
                            opacity: row.known ? 1 : 0.38
                            color: on ? Theme.blue : "transparent"
                            border { width: on ? 0 : 2; color: Theme.textMuted }
                            Icon { anchors.centerIn: parent; path: Icons.check; size: 18; color: Theme.primaryText; visible: box.on }
                        }
                        Column {
                            anchors { left: box.right; leftMargin: 16; right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                            spacing: 2
                            Text { width: parent.width; text: row.modelData.path; color: Theme.text; elide: Text.ElideMiddle; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                            Text {
                                width: parent.width
                                text: {
                                    const f = row.modelData
                                    const vague = f.unknown === 1 ? qsTr("1 file that doesn't say its console") : f.unknown ? qsTr("%1 files that don't say their console").arg(f.unknown) : ""
                                    if (!row.known) return f.unknown ? vague + qsTr(". Choose it here") : qsTr("No games were recognised. Choose which console these are for")
                                    const games = f.console === "several" && f.count ? f.about : f.count === 1 ? qsTr("1 game") : qsTr("%1 games").arg(f.count)
                                    return vague ? games + qsTr(", and ") + vague : games
                                }
                                color: row.known && row.modelData.count > 0 ? Theme.textMuted : Theme.yellow
                                elide: Text.ElideRight
                                font { family: Theme.font; pixelSize: Theme.textSmall }
                            }
                        }
                        MouseArea { id: ma; anchors.fill: parent; hoverEnabled: Input.device === "mouse"; cursorShape: Qt.PointingHandCursor; onClicked: area.press() }
                    }
                    Picker {
                        id: consolePicker
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        options: row.known ? root.consoles : [{ label: qsTr("Console…"), value: "" }].concat(root.consoles)
                        current: row.modelData.console
                        onPicked: v => { if (v) root.change(row.modelData.path, Object.assign({}, Library.emulators.describe(row.modelData.path, v), { on: true })) }
                    }
                }
            }
        }
    }
    Row {
        anchors.right: parent.right
        spacing: 8
        Button { id: browse; kind: root.list.length ? "text" : "filled"; icon: Icons.folderPlus; text: root.list.length ? qsTr("Another folder…") : qsTr("Choose a folder…"); onClicked: root.choose() }
        Button { kind: "text"; text: qsTr("Cancel"); onClicked: root.close() }
        Button {
            visible: root.list.length > 0
            kind: "filled"
            icon: Icons.plus
            text: root.games === 1 ? qsTr("Add 1 game") : qsTr("Add %1 games").arg(root.games)
            enabled: root.chosen.length > 0
            onClicked: { const all = root.chosen, n = root.games; root.close(); Library.emulators.add(all); root.added(n) }
        }
    }
}
