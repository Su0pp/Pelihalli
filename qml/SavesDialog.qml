import QtQuick

// A game's cloud saves: on or off, syncing now, and the copies to go back to.
Dialog {
    id: root
    property string gameId
    readonly property var saves: Library.saves
    readonly property var status: saves.state(gameId, saves.revision)
    readonly property var copies: opened ? saves.copies(gameId, saves.revision) : []
    property string picked: ""
    width: 600
    title: qsTr("Cloud saves")
    initial: toggle
    function show(id) { gameId = id; picked = ""; open() }

    Row {
        width: parent.width
        spacing: 16
        Column {
            width: parent.width - toggle.width - 16
            spacing: 4
            Text { width: parent.width; text: qsTr("Sync the saves of %1").arg(Library.get(root.gameId).name ?? ""); color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
            Text { width: parent.width; text: qsTr("Before it starts and after it closes, with %1.").arg(Theme.sourceName(Library.get(root.gameId).source)); color: Theme.textMuted; wrapMode: Text.Wrap; font { family: Theme.font; pixelSize: Theme.textSmall } }
        }
        Switch { id: toggle; anchors.verticalCenter: parent.verticalCenter; checked: !!root.status.on; onToggled: root.saves.setOn(root.gameId, !root.status.on) }
    }
    Row {
        width: parent.width
        spacing: 12
        Icon { anchors.verticalCenter: parent.verticalCenter; path: Theme.savesIcon(root.status); size: 24; color: root.status.state === "synced" ? Theme.green : root.status.state === "failed" || root.status.state === "ask" ? Theme.yellow : Theme.textMuted }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 36 - now.width - 12
            Text { width: parent.width; text: Theme.savesText(root.status); color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textBody } }
            Text { width: parent.width; visible: text !== ""; text: root.status.state === "failed" ? root.status.error ?? "" : ""; color: Theme.textMuted; wrapMode: Text.Wrap; font { family: Theme.font; pixelSize: Theme.textSmall } }
        }
        Button { id: now; icon: Icons.cloudSync; text: qsTr("Sync now"); enabled: !!root.status.on && !root.status.busy; onClicked: root.saves.sync(root.gameId) }
    }
    Text { text: qsTr("Copies on this computer"); color: Theme.textDim; font { family: Theme.font; pixelSize: Theme.textSmall; weight: Font.Medium } }
    Text {
        width: parent.width
        visible: root.copies.length === 0
        text: qsTr("None yet. One is made before every sync when the saves have changed, and the last few are kept.")
        color: Theme.textMuted
        wrapMode: Text.Wrap
        font { family: Theme.font; pixelSize: Theme.textBody }
    }
    Column {
        width: parent.width
        spacing: 4
        Repeater {
            model: root.copies.slice(0, 6)
            Row {
                id: line
                required property var modelData
                width: parent.width
                spacing: 12
                Icon { anchors.verticalCenter: parent.verticalCenter; path: line.modelData.cloud ? Icons.cloud : Icons.computer; size: 20; color: Theme.textMuted }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 32 - back.width - 12
                    text: Theme.moment(line.modelData.when) + (line.modelData.cloud ? "  ·  " + qsTr("from the cloud") : "")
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
                    onClicked: if (sure) { root.picked = ""; root.saves.restore(root.gameId, line.modelData.name) } else root.picked = line.modelData.name
                }
            }
        }
    }
    Row {
        anchors.right: parent.right
        spacing: 8
        Button { kind: "text"; icon: Icons.folder; text: qsTr("Open folder"); onClicked: root.saves.openFolder(root.gameId) }
        Button { kind: "filled"; text: qsTr("Done"); onClicked: root.close() }
    }
}
