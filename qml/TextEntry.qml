import QtQuick
import QtQuick.Window

// A text field in two steps, so a controller can pass over it: first it only has the focus,
// then Return, a click or typing starts editing. With a controller, editing opens the
// on-screen keyboard (the window's `keyboard`).
Rectangle {
    id: root
    property alias text: input.text
    property string placeholder
    property string icon
    property bool secret: false
    property bool pill: false
    readonly property bool editing: input.activeFocus
    property bool navigable: true
    property bool done: false // the Return that ended editing comes by here as well
    // Something typed by hand, as opposed to set from outside
    signal edited()
    signal accepted()

    function edit() {
        if (Input.device === "gamepad") Window.window.keyboard.openFor(root)
        else { input.forceActiveFocus(); input.selectAll() }
    }
    // For the on-screen keyboard and type-to-search
    function insert(t) { input.insert(input.cursorPosition, t); edited() }
    function erase() { if (input.cursorPosition > 0) { input.remove(input.cursorPosition - 1, input.cursorPosition); edited() } }
    function paste() { input.paste(); edited() }
    function startTyping(t) { input.forceActiveFocus(); input.cursorPosition = input.length; insert(t) }

    implicitWidth: 300
    implicitHeight: pill ? 40 : 48
    radius: pill ? height / 2 : Theme.radiusMedium
    color: editing ? Theme.surfaceHighest : pill ? Theme.surfaceHigh : Theme.bg
    border.width: editing ? 2 : pill ? 0 : 1
    border.color: editing ? Theme.blue : Theme.outline
    Behavior on color { ColorAnimation { duration: Theme.fast } }

    activeFocusOnTab: true
    Keys.onPressed: event => {
        if (input.activeFocus) {
            if (event.key === Qt.Key_Escape) { root.forceActiveFocus(); event.accepted = true }
            return
        }
        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            if (!done) edit()
            event.accepted = true
        } else if (event.text.length === 1 && event.text >= " " && event.text !== "\x7f"
                   && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier))) {
            startTyping(event.text)
            event.accepted = true
        }
    }

    FocusRing { target: root }

    Icon {
        id: glyph
        visible: root.icon !== ""
        anchors { left: parent.left; leftMargin: 14; verticalCenter: parent.verticalCenter }
        path: root.icon
        size: 20
        color: root.editing ? Theme.blue : Theme.textMuted
    }
    MouseArea { anchors.fill: parent; cursorShape: Qt.IBeamCursor; onPressed: input.forceActiveFocus() }
    TextInput {
        id: input
        anchors {
            left: glyph.visible ? glyph.right : parent.left; leftMargin: glyph.visible ? 10 : 16
            right: clear.visible ? clear.left : parent.right; rightMargin: 12
            verticalCenter: parent.verticalCenter
        }
        color: Theme.text
        selectionColor: Theme.primaryContainer
        selectedTextColor: Theme.primaryContainerText
        font { family: Theme.font; pixelSize: Theme.textBody }
        echoMode: root.secret ? TextInput.Password : TextInput.Normal
        selectByMouse: true
        clip: true
        onTextEdited: root.edited()
        onAccepted: { root.done = true; Qt.callLater(() => root.done = false); root.forceActiveFocus(); root.accepted() }

        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            visible: input.text === ""
            text: root.placeholder
            color: Theme.textFaint
            elide: Text.ElideRight
            font: input.font
        }
    }
    IconButton {
        id: clear
        navigable: false
        activeFocusOnTab: false
        anchors { right: parent.right; rightMargin: 4; verticalCenter: parent.verticalCenter }
        size: 32
        iconSize: 18
        visible: root.pill && input.text !== ""
        icon: Icons.close
        container: "transparent"
        onClicked: { input.clear(); root.edited(); root.forceActiveFocus() }
    }
}
