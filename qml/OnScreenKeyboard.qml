import QtQuick
import QtQuick.Controls.Basic as C
import QtQuick.Templates as T

// Typing with a controller. X erases, Y is a space, Menu or B finishes.
C.Popup {
    id: root
    property Item field: null
    property bool shift: false
    property bool symbols: false
    property bool done: false // closed with Done
    readonly property bool upper: shift || Input.rightTrigger

    function openFor(item) { field = item; shift = false; symbols = false; done = false; open() }

    readonly property var letters: ["1234567890", "qwertyuiopå", "asdfghjklöä", "zxcvbnm-_."]
    readonly property var marks: ["1234567890", "!?@#%&/\\|~", "()[]{}<>=+", "'\":;,.*^$-"]

    parent: T.Overlay.overlay
    x: (parent.width - width) / 2
    y: parent.height - height - 24
    property real size: Theme.zoom
    scale: size
    transformOrigin: C.Popup.Bottom
    width: Math.min(parent.width / size - 48, 760)
    padding: 18
    modal: true
    focus: true
    closePolicy: C.Popup.CloseOnEscape | C.Popup.CloseOnPressOutside
    T.Overlay.modal: Rectangle { color: Qt.rgba(0.05, 0.05, 0.08, 0.45) }

    enter: Transition {
        NumberAnimation { property: "y"; from: root.parent ? root.parent.height : 0; duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springDefault }
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Theme.fast } }
    background: Rectangle { radius: Theme.radiusXL; color: Theme.surfaceHigh; border { width: 1; color: Theme.outline } }
    onOpened: Nav.first(keys)
    // Only now, as accepting can close the dialog the field is in: with both closing at once, the focus
    // would end up in the one that's gone
    onClosed: {
        if (!field) return
        field.forceActiveFocus(Qt.TabFocusReason)
        if (done) field.accepted()
    }

    component Key: Rectangle {
        id: key
        property string label
        property string icon
        property real units: 1
        property bool lit: false
        property bool navigable: true
        signal pressed()
        width: units * keys.unit + (units - 1) * keys.gap
        height: 50
        radius: activeFocus ? height / 2 : Theme.radiusMedium
        color: activeFocus ? Theme.blue : lit ? Theme.primaryContainer : Theme.surfaceHighest
        readonly property color ink: activeFocus ? Theme.primaryText : Theme.text
        Behavior on radius { NumberAnimation { duration: Theme.medium; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springFast } }
        Keys.onReturnPressed: pressed()
        Keys.onEnterPressed: pressed()
        Text { anchors.centerIn: parent; visible: key.icon === ""; text: key.label; color: key.ink; font { family: Theme.font; pixelSize: Theme.textTitle + 2; weight: Font.Medium } }
        Icon { anchors.centerIn: parent; visible: key.icon !== ""; path: key.icon; size: 22; color: key.ink }
        MouseArea { anchors.fill: parent; onClicked: key.pressed() }
    }

    contentItem: Column {
        spacing: 14
        Keys.onPressed: event => {
            if (event.key === Qt.Key_F13) root.field.erase()
            else if (event.key === Qt.Key_F14) root.field.insert(" ")
            else if (event.key === Qt.Key_Menu) root.close()
            else if (event.key === Qt.Key_Backspace) root.field.erase()
            else if (event.text.length === 1 && event.text >= " ") root.field.insert(event.text)
            else { event.accepted = Nav.move(keys, event.key); return }
            event.accepted = true
        }
        Rectangle {
            width: parent.width
            height: 48
            radius: Theme.radiusMedium
            color: Theme.bg
            border { width: 2; color: Theme.blue }
            Text {
                anchors { fill: parent; leftMargin: 16; rightMargin: 16 }
                verticalAlignment: Text.AlignVCenter
                readonly property string value: root.field ? root.field.line ?? root.field.text : ""
                text: value === "" ? (root.field ? root.field.placeholder : "") : value + "▏"
                color: value === "" ? Theme.textFaint : Theme.text
                elide: Text.ElideLeft
                font { family: Theme.font; pixelSize: Theme.textTitle }
            }
        }
        Column {
            id: keys
            readonly property real gap: 6
            readonly property real unit: (root.availableWidth - 10 * gap) / 11
            width: parent.width
            spacing: gap
            Repeater {
                model: root.symbols ? root.marks : root.letters
                Row {
                    id: line
                    required property string modelData
                    required property int index
                    spacing: keys.gap
                    Repeater {
                        model: line.modelData.split("")
                        Key {
                            required property string modelData
                            label: root.upper ? modelData.toUpperCase() : modelData
                            onPressed: { root.field.insert(label); root.shift = false }
                        }
                    }
                    Key { visible: line.index === 0; icon: Icons.backspace; onPressed: root.field.erase() }
                }
            }
            Row {
                spacing: keys.gap
                Key { units: 1.5; icon: Icons.shift; lit: root.upper; onPressed: root.shift = !root.shift }
                Key { units: 1.5; label: root.symbols ? "abc" : "#+="; onPressed: { root.symbols = !root.symbols; forceActiveFocus() } }
                Key { visible: !!root.field?.several; units: 1.5; icon: Icons.newLine; onPressed: root.field.insert("\n") }
                Key { units: root.field?.several ? 3 : 4.5; label: qsTr("Space"); onPressed: root.field.insert(" ") }
                Key { units: 1.5; icon: Icons.paste; onPressed: root.field.paste() }
                Key { units: 2; label: qsTr("Done"); lit: true; onPressed: { root.done = true; root.close() } }
            }
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 18
            PadHint { button: "confirm"; text: qsTr("Type") }
            PadHint { button: "x"; text: qsTr("Erase") }
            PadHint { button: "y"; text: qsTr("Space") }
            PadHint { visible: !root.symbols; button: "trigger"; text: qsTr("Hold for capitals") }
            PadHint { button: "menu"; text: qsTr("Done") }
        }
    }
}
