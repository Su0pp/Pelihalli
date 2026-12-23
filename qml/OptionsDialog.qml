import QtQuick

// Launch options of an Epic Games or GOG game, written as in Steam.
Dialog {
    id: root
    property string gameId
    title: qsTr("Launch options")
    initial: options
    function edit(id) { gameId = id; options.text = Library.get(id).options ?? ""; open() }
    function save() { Library.setOptions(gameId, options.text); close() }

    Text {
        width: parent.width
        text: qsTr("For %1. “%command%” stands for the game itself: what comes before it wraps the game or sets variables, and what comes after goes to the game.").arg(Library.get(root.gameId).name ?? "")
        color: Theme.textMuted
        wrapMode: Text.Wrap
        font { family: Theme.font; pixelSize: Theme.textBody }
    }
    TextEntry { id: options; width: parent.width; placeholder: "MANGOHUD=1 gamemoderun %command% -fullscreen"; onAccepted: root.save() }
    Row {
        anchors.right: parent.right
        spacing: 8
        Button { kind: "text"; text: qsTr("Cancel"); onClicked: root.close() }
        Button { kind: "filled"; text: qsTr("Save"); onClicked: root.save() }
    }
}
