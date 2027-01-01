import QtQuick

// Setting up a controller: every button is asked for in turn, then tried before it's kept.
Dialog {
    id: root
    width: Math.min(700, maxWidth)
    closePolicy: Dialog.NoAutoClose
    title: Input.setup === "try" ? qsTr("Try it") : qsTr("Set up a controller")

    function begin() { Input.startSetup(); open() }
    onClosed: Input.cancelSetup()
    Connections {
        target: Input
        // Kept, cancelled, unplugged, or nothing pressed for a while
        function onSetupChanged() {
            if (Input.setup === "") root.close()
            else if (Input.setup === "try") keep.forceActiveFocus(Qt.TabFocusReason)
        }
    }

    function nameOf(key) {
        const glyph = Theme.padGlyph(key)
        switch (key) {
        case "a": case "b": case "x": case "y":
            // With both names when the controller has signs instead of letters
            return Input.padStyle === "playstation" ? qsTr("%1 (%2)").arg(key.toUpperCase()).arg(glyph) : glyph
        case "dpup": return qsTr("up on the d-pad")
        case "dpdown": return qsTr("down on the d-pad")
        case "dpleft": return qsTr("left on the d-pad")
        case "dpright": return qsTr("right on the d-pad")
        case "leftshoulder": return qsTr("the left shoulder button")
        case "rightshoulder": return qsTr("the right shoulder button")
        case "lefttrigger": return qsTr("the left trigger")
        case "righttrigger": return qsTr("the right trigger")
        case "back": return qsTr("Back, Select or Share")
        case "start": return qsTr("Start, Menu or Options")
        case "guide": return qsTr("the logo button")
        case "leftstick": return qsTr("the left stick, pressed in")
        case "rightstick": return qsTr("the right stick, pressed in")
        case "leftx": return qsTr("the left stick")
        case "lefty": return qsTr("the left stick")
        case "rightx": return qsTr("the right stick")
        case "righty": return qsTr("the right stick")
        }
        return ""
    }
    readonly property string key: Input.setupKey
    readonly property bool stick: ["leftx", "lefty", "rightx", "righty"].includes(key)

    PadDrawing {
        anchors.horizontalCenter: parent.horizontalCenter
        target: Input.setup === "ask" ? root.key : ""
        done: Input.setupDone
        pressed: Input.setup === "try" ? Input.pressed : []
        opacity: Input.setup === "pick" ? 0.5 : 1
    }
    Text {
        width: parent.width
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        text: Input.setup === "pick" ? qsTr("Press any button on the controller you want to set up")
            : Input.setup === "try" ? qsTr("Every button you press lights up")
            : root.key === "leftx" || root.key === "rightx" ? qsTr("Push %1 to the right").arg(root.nameOf(root.key))
            : root.stick ? qsTr("Pull %1 down").arg(root.nameOf(root.key))
            : qsTr("Press what should be %1").arg(root.nameOf(root.key))
        color: Theme.text
        font { family: Theme.font; pixelSize: Theme.textTitle + 4; weight: Font.Medium }
    }
    Text {
        width: parent.width
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        readonly property string used: Input.setupNote.startsWith("used:") ? Input.setupNote.slice(5) : ""
        text: Input.setupTimeLeft > 0 ? qsTr("Nothing pressed: closing without changes in %1 s").arg(Input.setupTimeLeft)
            : Input.setup === "pick" ? qsTr("Nothing changes until you keep the result.")
            : Input.setup === "try" ? qsTr("Keep it if it's right. Otherwise start again or cancel.")
            : used !== "" ? qsTr("That one is already %1. Press another.").arg(root.nameOf(used))
            : Input.setupNote === "stick" ? qsTr("That was a button. Move the stick instead.")
            : Input.setupNote === "needed" ? qsTr("This one is needed for the menus, so it can't be skipped.")
            : qsTr("Hold any button for a second to skip.")
        color: Input.setupTimeLeft > 0 || (Input.setup === "ask" && Input.setupNote !== "") ? Theme.yellow : Theme.textMuted
        font { family: Theme.font; pixelSize: Theme.textBody }
    }
    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        width: 320
        height: 6
        radius: 3
        opacity: Input.setup === "ask" ? 1 : 0
        color: Theme.surfaceHighest
        Rectangle {
            // Progress through the buttons, or towards skipping while one is held
            readonly property bool skipping: Input.setupHold > 0.25
            width: parent.width * (skipping ? Input.setupHold : Input.setupStep / Input.setupSteps)
            height: parent.height
            radius: 3
            color: skipping ? Theme.yellow : Theme.blue
        }
    }
    Row {
        anchors.right: parent.right
        spacing: 8
        Button { kind: "text"; text: qsTr("Cancel"); onClicked: Input.cancelSetup() }
        Button { visible: Input.setup === "ask"; enabled: Input.setupStep > 0; kind: "text"; text: qsTr("Previous"); onClicked: Input.setupBack() }
        Button { visible: Input.setup === "try"; text: qsTr("Start again"); onClicked: Input.setupAgain() }
        Button { id: keep; visible: Input.setup === "try"; kind: "filled"; text: qsTr("Keep"); onClicked: Input.keepSetup() }
    }
}
