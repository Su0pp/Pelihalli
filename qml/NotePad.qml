import QtQuick
import QtQuick.Window

// Several lines to write in, in two steps like TextEntry: first it only has the focus, then Return, a
// click or typing starts writing. With a controller that's the on-screen keyboard.
Rectangle {
    id: root
    property alias text: input.text
    property string placeholder
    property real textSize: Theme.textBody
    readonly property bool several: true // for the on-screen keyboard: it has a key for a new line
    readonly property string line: input.text.slice(input.text.lastIndexOf("\n", input.cursorPosition - 1) + 1, input.cursorPosition) // up to the cursor
    readonly property bool editing: input.activeFocus
    readonly property real wanted: input.implicitHeight + 32
    property bool navigable: true
    signal edited()
    signal accepted()

    function edit() {
        if (Input.device === "gamepad") { input.cursorPosition = input.length; Window.window.keyboard.openFor(root) }
        else { input.forceActiveFocus(); input.cursorPosition = input.length }
    }
    // Return in a list begins its next line, and on an empty one ends the list
    function newLine() {
        const at = input.cursorPosition, m = /^(\s*[-*+] )(\[[ xX]\] )?(.*)$/.exec(line)
        if (m && m[3].trim() === "") input.remove(at - line.length, at)
        else input.insert(at, "\n" + (m ? m[1] + (m[2] ? "[ ] " : "") : ""))
        edited()
    }
    function insert(t) { if (t === "\n") { newLine(); return } input.insert(input.cursorPosition, t); edited() }
    function erase() { if (input.cursorPosition > 0) { input.remove(input.cursorPosition - 1, input.cursorPosition); edited() } }
    function paste() { input.paste(); edited() }

    radius: Theme.radiusLarge
    color: editing ? Theme.surfaceHighest : Theme.bg
    border { width: editing ? 2 : 1; color: editing ? Theme.blue : Theme.outlineDim }
    Behavior on color { ColorAnimation { duration: Theme.fast } }
    activeFocusOnTab: true
    Keys.onPressed: event => {
        if (input.activeFocus) {
            if (event.key === Qt.Key_Escape) root.forceActiveFocus(Qt.TabFocusReason)
            // The arrows stay in the text, also at its ends
            event.accepted = [Qt.Key_Escape, Qt.Key_Up, Qt.Key_Down, Qt.Key_Left, Qt.Key_Right, Qt.Key_PageUp, Qt.Key_PageDown].includes(event.key)
        } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            if (!event.isAutoRepeat) edit()
            event.accepted = true
        } else if (event.text.length === 1 && event.text >= " " && event.text !== "\x7f" && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier))) {
            input.forceActiveFocus()
            input.cursorPosition = input.length
            insert(event.text)
            event.accepted = true
        }
    }
    FocusRing { target: root }
    Flickable {
        id: flick
        anchors { fill: parent; margins: 16 }
        clip: true
        contentWidth: width
        contentHeight: Math.max(height, input.implicitHeight)
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height
        TextEdit {
            id: input
            width: flick.width
            height: Math.max(flick.height, implicitHeight)
            wrapMode: TextEdit.Wrap
            textFormat: TextEdit.PlainText
            color: Theme.text
            selectionColor: Theme.primaryContainer
            selectedTextColor: Theme.primaryContainerText
            selectByMouse: true
            font { family: Theme.font; pixelSize: root.textSize }
            onTextChanged: if (activeFocus) root.edited()
            Keys.onReturnPressed: root.newLine()
            Keys.onEnterPressed: root.newLine()
            onCursorRectangleChanged: {
                if (cursorRectangle.y < flick.contentY) flick.contentY = cursorRectangle.y
                else if (cursorRectangle.y + cursorRectangle.height > flick.contentY + flick.height) flick.contentY = cursorRectangle.y + cursorRectangle.height - flick.height
            }
            Text { width: parent.width; visible: input.text === ""; text: root.placeholder; color: Theme.textFaint; wrapMode: Text.Wrap; font: input.font }
        }
    }
}
