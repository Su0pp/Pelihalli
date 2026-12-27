import QtQuick

// Where and how to install a game from a store.
Dialog {
    id: root
    property string gameId
    property FilePicker picker
    property string platform: "windows"
    property bool dlc: true
    readonly property var game: Library.get(gameId)
    readonly property bool files: Theme.isDirect(game.source ?? "")
    readonly property var offer: Library.stores.offer.id === gameId ? Library.stores.offer : ({ state: "loading" })
    readonly property bool ready: offer.state === "ready"
    readonly property var extras: ready ? offer.dlc ?? [] : []
    readonly property var languages: offer.languages ?? []
    readonly property real space: Library.stores.freeSpace(folder.text)
    readonly property bool fits: !ready || space <= 0 || space > offer.disk
    width: 600
    title: qsTr("Install %1").arg(game.name ?? "")
    initial: go

    function ask(id) {
        gameId = id
        const on = Library.get(id).platforms
        platform = on.includes("linux") ? "linux" : "windows" // made for this system, when there is one
        dlc = true
        folder.text = Library.stores.defaultFolder()
        Library.stores.ask(id, platform)
        open()
    }
    function size(bytes) { return Qt.locale().formattedDataSize(bytes, 1) }

    component Label: Text {
        color: Theme.textDim
        font { family: Theme.font; pixelSize: Theme.textSmall; weight: Font.Medium }
    }
    component Note: Text {
        width: parent.width
        color: Theme.textMuted
        wrapMode: Text.Wrap
        font { family: Theme.font; pixelSize: Theme.textSmall }
    }

    Column {
        width: parent.width
        spacing: 6
        visible: (root.game.platforms ?? []).length > 1
        Label { text: qsTr("Version") }
        Segmented {
            options: [{ label: qsTr("Linux"), value: "linux" }, { label: qsTr("Windows, with Proton"), value: "windows" }]
            current: root.platform
            onPicked: v => { if (v !== root.platform) { root.platform = v; Library.stores.ask(root.gameId, v) } }
        }
        Note { text: root.platform === "linux" ? qsTr("If the Linux version doesn't start or is out of date, the Windows one often works better.") : qsTr("Usually the newest version of the game.") }
    }
    Column {
        width: parent.width
        spacing: 6
        Label { text: qsTr("Folder") }
        Row {
            width: parent.width
            spacing: 8
            TextEntry { id: folder; width: parent.width - browse.width - 8; icon: Icons.disk }
            Button { id: browse; height: 48; text: qsTr("Browse"); onClicked: root.picker.pickFolder(qsTr("Where to install it"), folder.text, p => folder.text = p) }
        }
        Note {
            color: root.fits ? Theme.textMuted : Theme.yellow
            text: root.fits ? qsTr("The game gets a folder of its own there. %1 free.").arg(root.size(root.space)) : qsTr("There isn't enough space: only %1 free.").arg(root.size(root.space))
        }
    }
    Column {
        width: parent.width
        spacing: 6
        visible: root.languages.length > 1
        Label { text: root.files ? qsTr("Download") : qsTr("Language") }
        Picker { options: root.languages; current: root.offer.language; onPicked: v => Library.stores.ask(root.gameId, root.platform, v) }
    }
    Row {
        width: parent.width
        spacing: 16
        visible: root.extras.length > 0
        Column {
            width: parent.width - extra.width - 16
            Text { text: qsTr("With your DLC"); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
            Note { text: root.extras.join(", "); maximumLineCount: 2; elide: Text.ElideRight }
        }
        Switch { id: extra; anchors.verticalCenter: parent.verticalCenter; checked: root.dlc; onToggled: root.dlc = !root.dlc }
    }
    Text {
        width: parent.width
        text: root.offer.state === "failed" ? root.offer.error
            : !root.ready ? qsTr("Asking %1 how big it is…").arg(Theme.sourceName(root.game.source))
            : root.files ? (root.offer.download > 0 ? qsTr("Downloads %1. Unpacked it takes more, usually up to twice as much.").arg(root.size(root.offer.download)) : qsTr("%1 doesn't say how big it is.").arg(Theme.sourceName(root.game.source)))
            : qsTr("Downloads %1 and takes %2.").arg(root.size(root.offer.download)).arg(root.size(root.offer.disk)) + (root.extras.length && root.dlc ? " " + qsTr("DLC comes on top.") : "")
        color: root.offer.state === "failed" ? Theme.yellow : Theme.text
        wrapMode: Text.Wrap
        font { family: Theme.font; pixelSize: Theme.textBody }
    }
    Note {
        visible: root.platform === "windows" && !Library.umuFound
        color: Theme.yellow
        text: qsTr("Windows games run with Proton through umu-launcher, which isn't installed. The game can be installed now, but not played before that.")
    }
    Button {
        kind: "text"
        icon: Icons.disk
        text: qsTr("It's already on this computer…")
        onClicked: root.picker.pickFolder(qsTr("The folder %1 is in").arg(root.game.name ?? ""), folder.text, p => { root.close(); Library.stores.importFolder(root.gameId, p) })
    }
    Row {
        anchors.right: parent.right
        spacing: 8
        Button { kind: "text"; text: qsTr("Cancel"); onClicked: root.close() }
        Button { visible: root.offer.state === "failed"; icon: Icons.refresh; text: qsTr("Try again"); onClicked: Library.stores.ask(root.gameId, root.platform) }
        Button {
            id: go
            kind: "filled"
            icon: Icons.download
            text: qsTr("Install")
            enabled: root.ready && root.fits && folder.text.trim() !== ""
            onClicked: { root.close(); Library.stores.install(root.gameId, folder.text, root.platform, root.offer.language ?? "", root.dlc && root.extras.length > 0) }
        }
    }
}
