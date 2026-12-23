import QtQuick

// Adding a game of your own, or changing one.
Dialog {
    id: root
    property string gameId
    property FilePicker picker
    signal saved(string id, bool added)
    // The name follows the file until it's typed by hand
    property bool named: false

    function edit(id) {
        const g = id ? Library.get(id) : ({})
        gameId = id
        named = !!id
        file.text = g.path ?? ""
        name.text = g.name ?? ""
        options.text = g.options ?? ""
        cover.text = g.ownCover ?? ""
        proton.value = g.proton ?? ""
        open()
    }
    title: gameId ? qsTr("Edit game") : qsTr("Add a game")
    initial: gameId ? name : browse

    component Label: Text {
        color: Theme.textDim
        font { family: Theme.font; pixelSize: Theme.textSmall; weight: Font.Medium }
    }

    Column {
        width: parent.width
        spacing: 6
        Label { text: qsTr("Game file") }
        Row {
            width: parent.width
            spacing: 8
            TextEntry {
                id: file
                width: parent.width - browse.width - 8
                placeholder: qsTr("Program, script, AppImage or .exe")
                onTextChanged: if (!root.named) name.text = Library.nameFromPath(text)
            }
            Button {
                id: browse
                height: 48
                text: qsTr("Browse")
                onClicked: root.picker.pick(qsTr("Choose the game's file"), [], file.text, p => file.text = p)
            }
        }
        Text {
            width: parent.width
            visible: Library.isWindowsProgram(file.text)
            text: Library.umuFound ? qsTr("Windows game: it will run with Proton.") : qsTr("Windows games run with Proton through umu-launcher, which isn't installed.")
            color: Library.umuFound ? Theme.textMuted : Theme.yellow
            wrapMode: Text.Wrap
            font { family: Theme.font; pixelSize: Theme.textSmall }
        }
    }
    Column {
        width: parent.width
        spacing: 6
        Label { text: qsTr("Name") }
        TextEntry { id: name; width: parent.width; onEdited: root.named = text !== "" }
    }
    Column {
        width: parent.width
        spacing: 6
        Label { text: qsTr("Launch options") }
        TextEntry { id: options; width: parent.width; placeholder: "MANGOHUD=1 gamemoderun %command% -fullscreen" }
    }
    Column {
        width: parent.width
        spacing: 6
        visible: Library.isWindowsProgram(file.text)
        Label { text: qsTr("Proton version") }
        ProtonPicker { id: proton; forGame: true; onPicked: v => value = v }
    }
    Column {
        width: parent.width
        spacing: 6
        Label { text: qsTr("Cover picture") }
        Row {
            width: parent.width
            spacing: 8
            TextEntry { id: cover; width: parent.width - browseCover.width - 8; placeholder: qsTr("Optional") }
            Button {
                id: browseCover
                height: 48
                text: qsTr("Browse")
                onClicked: root.picker.pick(qsTr("Choose a cover"), ["png", "jpg", "jpeg", "webp"], cover.text, p => cover.text = p)
            }
        }
    }
    Row {
        anchors.right: parent.right
        spacing: 8
        Button { kind: "text"; text: qsTr("Cancel"); onClicked: root.close() }
        Button {
            kind: "filled"
            enabled: file.text.trim() !== ""
            text: root.gameId ? qsTr("Save") : qsTr("Add")
            onClicked: {
                const id = Library.saveOwn(root.gameId, { path: file.text, name: name.text, options: options.text, cover: cover.text, proton: proton.value })
                if (id === "") return // the reason is in a message
                root.close()
                root.saved(id, root.gameId === "")
            }
        }
    }
}
