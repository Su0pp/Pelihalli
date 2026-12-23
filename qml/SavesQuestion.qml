import QtQuick

// Both this computer and the store have newer saves than last time, and only you know which
// ones to go on with.
Dialog {
    id: root
    readonly property var question: Library.saves.question
    property string answer: ""
    width: 600
    title: qsTr("Which saves of %1?").arg(question.name ?? "")
    initial: later // it can open while buttons are being pressed; a slip must not choose
    onQuestionChanged: if (question.id) { answer = ""; open() } else close()
    onClosed: if (question.id) Library.saves.answer(answer)
    function choose(a) { answer = a; close() }

    component Side: Rectangle {
        id: side
        property string icon
        property string name
        property real time
        property bool newer
        signal clicked()
        property bool navigable: true
        width: (parent.width - 12) / 2
        height: 132
        radius: Theme.radiusLarge
        color: ma.containsMouse || activeFocus && Input.device !== "mouse" ? Theme.primaryContainer : Theme.surfaceHighest
        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) clicked() }
        Keys.onEnterPressed: clicked()
        FocusRing { target: side }
        Column {
            anchors { left: parent.left; right: parent.right; margins: 18; verticalCenter: parent.verticalCenter }
            spacing: 6
            Icon { path: side.icon; size: 28; color: Theme.blue }
            Text { width: parent.width; text: side.name; color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textTitle; weight: Font.Medium } }
            Text { width: parent.width; text: Theme.moment(side.time) + (side.newer ? "  ·  " + qsTr("newer") : ""); color: side.newer ? Theme.green : Theme.textMuted; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textBody } }
        }
        MouseArea { id: ma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: side.clicked() }
    }

    Text {
        width: parent.width
        text: qsTr("The saves on this computer and the ones in the cloud are different, and it isn't clear which to keep. The others are replaced.")
        color: Theme.textDim
        wrapMode: Text.Wrap
        lineHeight: 1.2
        font { family: Theme.font; pixelSize: Theme.textBody }
    }
    Row {
        width: parent.width
        spacing: 12
        Side { icon: Icons.computer; name: qsTr("This computer's"); time: root.question.local ?? 0; newer: (root.question.local ?? 0) > (root.question.cloud ?? 0); onClicked: root.choose("local") }
        Side { icon: Icons.cloud; name: qsTr("The cloud's"); time: root.question.cloud ?? 0; newer: (root.question.cloud ?? 0) > (root.question.local ?? 0); onClicked: root.choose("cloud") }
    }
    Text {
        width: parent.width
        text: qsTr("A copy of this computer's saves was made, under Cloud saves in the game's menu.")
        color: Theme.textMuted
        wrapMode: Text.Wrap
        font { family: Theme.font; pixelSize: Theme.textSmall }
    }
    Button { id: later; anchors.right: parent.right; kind: "text"; text: qsTr("Not now, change nothing"); onClicked: root.close() }
}
