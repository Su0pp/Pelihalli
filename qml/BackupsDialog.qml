import QtQuick

// The backups of a game's saves: where the saves are, a backup now, and the ones to go back to.
Dialog {
    id: root
    property string gameId
    property var picker // Main's FilePicker
    readonly property var backups: Library.backups
    readonly property var status: opened ? backups.state(gameId, backups.revision) : ({})
    readonly property var copies: opened ? backups.copies(gameId, backups.revision) : []
    readonly property var places: status.places ?? []
    property string picked: ""
    width: 640
    title: qsTr("Save backups")
    initial: now
    function show(id) { gameId = id; picked = ""; backups.look(id); open() }
    function short(path) { return path.replace(FileBrowser.home(), "~") }

    Row {
        width: parent.width
        spacing: 16
        Column {
            width: parent.width - toggle.width - 16
            spacing: 4
            Text { width: parent.width; text: qsTr("Back up %1 after playing").arg(Library.get(root.gameId).name ?? ""); color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
            Text {
                width: parent.width
                text: !root.backups.automatic ? qsTr("Turned off for all games in Settings.")
                    : root.status.shared ? qsTr("%1 keeps the saves of all its games together, so they share these backups. Going back to one changes the others too.").arg(root.status.shared)
                    : qsTr("When its saves have changed. The last 8 backups are kept.")
                color: root.status.shared ? Theme.yellow : Theme.textMuted
                wrapMode: Text.Wrap
                font { family: Theme.font; pixelSize: Theme.textSmall }
            }
        }
        Switch { id: toggle; anchors.verticalCenter: parent.verticalCenter; enabled: root.backups.automatic; checked: !!root.status.on && root.backups.automatic; onToggled: root.backups.setOn(root.gameId, !root.status.on) }
    }
    Row {
        width: parent.width
        spacing: 12
        Icon { anchors.verticalCenter: parent.verticalCenter; path: root.places.length ? Icons.folder : Icons.warning; size: 24; color: root.places.length || !root.status.looked ? Theme.textMuted : Theme.yellow }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 36 - place.width - 12
            spacing: 2
            Text {
                width: parent.width
                text: !root.status.looked ? qsTr("Looking for its saves…") : root.places.length ? root.places.slice(0, 3).map(root.short).join("\n") : root.status.error ?? ""
                color: Theme.text
                wrapMode: root.places.length ? Text.NoWrap : Text.Wrap
                elide: root.places.length ? Text.ElideMiddle : Text.ElideNone
                font { family: Theme.font; pixelSize: Theme.textBody }
            }
            Text { visible: root.places.length > 3; text: qsTr("and %1 more").arg(root.places.length - 3); color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
        }
        Button {
            id: place
            anchors.verticalCenter: parent.verticalCenter
            kind: "text"
            text: root.status.chosen ? qsTr("Find it for me") : qsTr("Choose folder…")
            onClicked: root.status.chosen ? root.backups.choosePlace(root.gameId, "")
                : root.picker.pickFolder(qsTr("The folder with this game's saves"), root.places[0] ?? "", p => root.backups.choosePlace(root.gameId, p))
        }
    }
    Text { text: qsTr("Backups"); color: Theme.textDim; font { family: Theme.font; pixelSize: Theme.textSmall; weight: Font.Medium } }
    Text {
        width: parent.width
        visible: root.copies.length === 0
        text: qsTr("None yet.")
        color: Theme.textMuted
        font { family: Theme.font; pixelSize: Theme.textBody }
    }
    Column {
        width: parent.width
        spacing: 4
        Repeater {
            model: root.copies.slice(0, Math.max(2, Math.floor((root.maxHeight - 380) / 48)))
            Row {
                id: line
                required property var modelData
                width: parent.width
                spacing: 12
                Icon { anchors.verticalCenter: parent.verticalCenter; path: Icons.history; size: 20; color: Theme.textMuted }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 32 - back.width - 12
                    text: Theme.moment(line.modelData.when) + "  ·  " + Qt.locale().formattedDataSize(line.modelData.size, 1)
                    color: Theme.text
                    elide: Text.ElideRight
                    font { family: Theme.font; pixelSize: Theme.textBody }
                }
                // Pressed twice, so one slip doesn't change anything
                Button {
                    id: back
                    readonly property bool sure: root.picked === line.modelData.name
                    kind: sure ? "filled" : "text"
                    text: sure ? qsTr("Replace the saves") : qsTr("Go back to this")
                    enabled: !root.status.busy
                    onClicked: if (sure) { root.picked = ""; root.backups.restore(root.gameId, line.modelData.name) } else root.picked = line.modelData.name
                }
            }
        }
    }
    Row {
        anchors.right: parent.right
        spacing: 8
        Button { kind: "text"; icon: Icons.folder; text: qsTr("Open folder"); onClicked: root.backups.openFolder(root.gameId) }
        Button { kind: "text"; text: qsTr("Done"); onClicked: root.close() }
        Button { id: now; kind: "filled"; icon: Icons.saveBackup; text: root.status.busy ? qsTr("Backing up…") : qsTr("Back up now"); enabled: !root.status.busy; onClicked: root.backups.backUp(root.gameId) }
    }
}
