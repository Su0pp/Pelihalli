import QtQuick
import QtQuick.Window

// A game's note. Lines like "- [ ] find the key" are shown as a list to tick off, until the note is
// written in again.
Item {
    id: box
    property string gameId
    property real textSize: Theme.textBody
    property bool prominent: false   // the title
    property bool canOpen: false     // has a button for the file
    property real limit: 0           // how tall it gets before it scrolls; 0 fills its height
    readonly property string note: Library.notes.of(gameId, Library.notes.revision)
    readonly property var lines: note.replace(/\s+$/, "").split("\n").map(l => {
        const m = /^(\s*)[-*+] \[([ xX])\] ?(.*)$/.exec(l)
        return m ? { tick: true, done: m[2] !== " ", text: m[3], depth: Math.min(4, Math.floor(m[1].replace(/\t/g, "  ").length / 2)) }
                 : { tick: false, done: false, text: l.replace(/^#{1,6} /, ""), depth: 0, heading: /^#{1,6} /.test(l) }
    })
    readonly property int total: lines.filter(l => l.tick).length
    readonly property int done: lines.filter(l => l.done).length
    readonly property var keyboard: Window.window?.keyboard ?? null
    readonly property bool typing: !!keyboard && keyboard.opened && keyboard.field === pad
    property bool begun: false
    readonly property bool listed: total > 0 && !begun && !pad.editing && !typing

    function focusNote() {
        if (!listed) { pad.forceActiveFocus(Qt.TabFocusReason); return }
        for (let i = 0; i < rows.count; ++i) if (lines[i]?.tick && !lines[i].done) { rows.itemAt(i).forceActiveFocus(Qt.TabFocusReason); return }
        Nav.first(sheet)
    }
    function tick(i) {
        const all = note.split("\n")
        all[i] = all[i].replace(/^(\s*[-*+] \[)([ xX])/, (m, a, b) => a + (b === " " ? "x" : " "))
        Library.notes.set(gameId, all.join("\n"))
    }
    function write(more) {
        begun = true
        if (more) { const t = note.replace(/\s+$/, ""); Library.notes.set(gameId, (t === "" ? "" : t + "\n") + "- [ ] ") }
        pad.load()
        pad.edit()
        settle.restart()
    }
    // After writing: without the empty ones at the end, and back to the list
    function finish() {
        if (pad.editing || typing) return
        const had = pad.activeFocus
        begun = false
        const t = note.replace(/(\n?[ \t]*[-*+] \[[ xX]\][ \t]*)+$/, "")
        if (t !== note) { Library.notes.set(gameId, t); pad.load() }
        if (had && listed) pencil.forceActiveFocus(Qt.TabFocusReason)
    }
    Timer { id: settle; interval: 700; onTriggered: box.finish() } // if it never came to writing
    Connections { target: box.keyboard; ignoreUnknownSignals: true; function onClosed() { Qt.callLater(box.finish) } }

    implicitHeight: 42 + (limit > 0 ? Math.min(limit, listed ? sheet.implicitHeight + 32 : Math.max(pad.text === "" && !pad.editing ? 56 : 96, pad.wanted)) : 0)

    Item {
        id: head
        width: parent.width
        height: 32
        Text { id: title; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Notes"); color: box.prominent ? Theme.text : Theme.textDim; font { family: Theme.font; pixelSize: box.prominent ? Theme.textTitle : Theme.textBody; weight: Font.Medium } }
        Text { anchors { left: title.right; leftMargin: 12; verticalCenter: parent.verticalCenter } visible: box.total > 0; text: qsTr("%1 of %2").arg(box.done).arg(box.total); color: box.done === box.total ? Theme.green : Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
        Row {
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: 6
            IconButton { size: 32; iconSize: 18; icon: Icons.checklist; tip: qsTr("Add something to tick off"); onClicked: box.write(true) }
            IconButton { id: pencil; visible: box.total > 0; size: 32; iconSize: 18; icon: Icons.pencil; tip: qsTr("Write"); onClicked: box.write(false) }
            IconButton { visible: box.canOpen && box.note.trim() !== ""; size: 32; iconSize: 18; icon: Icons.open; tip: qsTr("Open the file"); onClicked: Library.notes.openFile(box.gameId) }
        }
    }
    GameNote {
        id: pad
        anchors { left: parent.left; right: parent.right; top: head.bottom; topMargin: 10; bottom: parent.bottom }
        gameId: box.gameId
        textSize: box.textSize
        visible: !box.listed
        navigable: visible
        onEditingChanged: if (!editing) Qt.callLater(box.finish)
    }
    Rectangle {
        anchors.fill: pad
        visible: box.listed
        radius: Theme.radiusLarge
        color: Theme.bg
        border { width: 1; color: Theme.outlineDim }
        Flickable {
            id: flick
            anchors { fill: parent; margins: 8 }
            clip: true
            contentHeight: sheet.implicitHeight + 16
            boundsBehavior: Flickable.StopAtBounds
            interactive: contentHeight > height
            WheelScroll { flickable: flick; enabled: flick.interactive }
            Column {
                id: sheet
                y: 8
                width: flick.width
                Repeater {
                    id: rows
                    model: box.lines.length // a number, so that ticking one off doesn't make them anew
                    Item {
                        id: row
                        required property int index
                        readonly property var entry: box.lines[index] ?? ({ tick: false, done: false, text: "", depth: 0 })
                        property bool navigable: entry.tick && visible
                        activeFocusOnTab: navigable
                        width: sheet.width
                        height: entry.text === "" && !entry.tick ? 12 : words.implicitHeight + (entry.tick ? 14 : 6)
                        Keys.onReturnPressed: event => { if (!event.isAutoRepeat && entry.tick) box.tick(index) }
                        Keys.onEnterPressed: if (entry.tick) box.tick(index)
                        Keys.onSpacePressed: if (entry.tick) box.tick(index)
                        Rectangle { id: back; anchors.fill: parent; radius: Theme.radiusMedium; color: Theme.text; opacity: row.entry.tick && over.containsMouse ? 0.05 : 0 }
                        FocusRing { target: back; visible: row.activeFocus && row.entry.tick }
                        Rectangle {
                            id: mark
                            x: 10 + row.entry.depth * 24
                            y: 7 + (words.lineCount > 1 ? 1 : (words.implicitHeight - height) / 2)
                            visible: row.entry.tick
                            width: 20; height: 20
                            radius: row.entry.done ? 10 : 6
                            color: row.entry.done ? Theme.green : "transparent"
                            border { width: row.entry.done ? 0 : 2; color: Theme.textMuted }
                            Behavior on radius { NumberAnimation { duration: Theme.medium; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springFast } }
                            Behavior on color { ColorAnimation { duration: Theme.fast } }
                            Icon { anchors.centerIn: parent; visible: row.entry.done; path: Icons.check; size: 14; color: Theme.bg }
                        }
                        Text {
                            id: words
                            anchors { left: parent.left; leftMargin: row.entry.tick ? mark.x + 32 : 10; right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                            text: row.entry.text
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            color: row.entry.done ? Theme.textMuted : Theme.text
                            font { family: Theme.font; pixelSize: box.textSize; strikeout: row.entry.done; weight: row.entry.heading ? Font.Medium : Font.Normal }
                        }
                        MouseArea { id: over; anchors.fill: parent; enabled: row.entry.tick; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: box.tick(row.index) }
                    }
                }
            }
        }
    }
}
