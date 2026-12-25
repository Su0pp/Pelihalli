import QtQuick
import QtQuick.Layouts

// What games take up, what removed ones left behind, and moving games to another drive.
Flickable {
    id: page
    contentHeight: col.implicitHeight + Theme.edge + 72
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    WheelScroll { flickable: page }
    signal gameMenu(string id, Item item)
    signal clean(var paths, string size, bool saves, string title)

    readonly property var storage: Library.storage
    readonly property var found: storage.found
    readonly property var drives: found.drives ?? []
    readonly property var leftovers: found.leftovers ?? []
    property string drive: ""
    property bool everything: false
    readonly property var games: (found.games ?? []).filter(g => drive === "" || g.drive === drive)
    readonly property var kinds: [
        { key: "games", name: qsTr("Games"), color: Theme.blue }, { key: "windows", name: qsTr("Proton folders"), color: Theme.purple },
        { key: "tools", name: qsTr("Proton and tools"), color: Theme.cyan }, { key: "mods", name: qsTr("Mods"), color: Theme.green },
        { key: "backups", name: qsTr("Save backups"), color: Theme.yellow }, { key: "other", name: qsTr("Shaders, artwork and more"), color: Theme.orange }]

    function reset() { contentY = 0; if (!storage.looking) storage.look() }
    function toEnd() { contentY = Math.max(0, contentHeight - height) }
    function size(bytes) { return Qt.locale().formattedDataSize(bytes, 1) }
    function sum(kind) { return drives.reduce((s, d) => s + (d[kind] ?? 0), 0) }
    // Whatever had the focus may have gone with a list that was measured again
    function settle() { if (visible && !(page.Window.window?.activeFocusItem?.navigable)) Nav.first(page) }
    function leftoverText(l) {
        return { windows: qsTr("Proton folder of a game that isn't installed. It may hold saves."), shaders: qsTr("Steam's shaders for a game that isn't installed"),
                 game: qsTr("In Steam's games folder, but of no installed game. Often mods, settings or saves."), mods: qsTr("Mods of a game that isn't installed"),
                 installer: qsTr("Downloaded again when needed") }[l.kind] ?? ""
    }

    ColumnLayout {
        id: col
        x: Theme.edge
        y: Theme.edge
        width: Math.min(page.width - 2 * Theme.edge, 1100)
        spacing: Theme.pad

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Text { text: qsTr("Storage"); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textHeadline; weight: Font.Medium } }
            Item { Layout.fillWidth: true }
            // Not disabled while it looks, as that would lose the focus
            Button { icon: Icons.refresh; opacity: page.storage.looking ? 0.5 : 1; text: page.storage.looking ? qsTr("Measuring…") : qsTr("Measure again"); onClicked: if (!page.storage.looking) page.storage.look() }
        }
        Text {
            visible: page.drives.length === 0
            text: qsTr("Measuring what everything takes up. The first time can take a while.")
            color: Theme.textMuted
            font { family: Theme.font; pixelSize: Theme.textBody }
        }

        Repeater {
            model: page.drives
            Card {
                id: disk
                required property var modelData
                readonly property real ours: page.kinds.reduce((s, k) => s + modelData[k.key], 0)
                readonly property real rest: Math.max(0, modelData.total - modelData.free - ours)
                Layout.fillWidth: true
                title: modelData.name
                subtitle: qsTr("%1 free of %2").arg(page.size(modelData.free)).arg(page.size(modelData.total)) + (modelData.path === "/" ? "" : "  ·  " + modelData.path)
                icon: Icons.disk
                accent: modelData.free < modelData.total * 0.1 ? Theme.orange : Theme.blue
                lobes: 10; hoverLobes: 7
                value: page.size(ours).split(/\s/)[0]
                unit: page.size(ours).split(/\s/).pop()
                Item {
                    id: bar
                    Layout.fillWidth: true
                    implicitHeight: 22
                    Rectangle { anchors.fill: parent; radius: 11; color: Theme.surfaceHigh }
                    Row {
                        id: parts
                        anchors.fill: parent
                        spacing: 3
                        Repeater {
                            model: page.kinds.map(k => ({ color: k.color, size: disk.modelData[k.key] })).concat([{ color: Theme.outline, size: disk.rest }]).filter(p => p.size / Math.max(1, disk.modelData.total) > 0.002)
                            Rectangle {
                                required property var modelData
                                width: Math.max(6, (bar.width - 24) * modelData.size / Math.max(1, disk.modelData.total))
                                height: bar.height
                                radius: Math.min(width / 2, 11)
                                color: modelData.color
                            }
                        }
                    }
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: 18
                    Repeater {
                        model: page.kinds.filter(k => disk.modelData[k.key] > 0).map(k => ({ name: k.name, color: k.color, size: disk.modelData[k.key] })).concat([{ name: qsTr("Everything else"), color: Theme.outline, size: disk.rest }])
                        Row {
                            id: legend
                            required property var modelData
                            spacing: 8
                            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 12; height: 12; radius: 4; color: legend.modelData.color }
                            Text { text: legend.modelData.name; color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
                            Text { text: page.size(legend.modelData.size); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textSmall; weight: Font.Medium } }
                        }
                    }
                }
            }
        }

        Card {
            id: left
            Layout.fillWidth: true
            visible: page.leftovers.length > 0
            title: qsTr("Left behind")
            subtitle: qsTr("Of games that aren't installed any more. They only go to the trash, so you can still change your mind.")
            icon: Icons.magic
            accent: Theme.orange
            lobes: 7; hoverLobes: 11
            readonly property real all: page.leftovers.reduce((s, l) => s + l.size, 0)
            readonly property var plain: page.leftovers.filter(l => !l.saves)
            property bool open: false
            value: page.size(all).split(/\s/)[0]
            unit: page.size(all).split(/\s/).pop()
            Column {
                Layout.fillWidth: true
                spacing: 4
                Repeater {
                    // By number, so that measuring again keeps the place
                    model: left.open ? page.leftovers.length : Math.min(5, page.leftovers.length)
                    onCountChanged: Qt.callLater(page.settle)
                    Item {
                        id: line
                        required property int index
                        readonly property var entry: page.leftovers[index] ?? ({ title: "", size: 0, path: "" })
                        width: parent.width
                        height: 56
                        Column {
                            anchors { left: parent.left; right: amount.left; rightMargin: 16; verticalCenter: parent.verticalCenter }
                            spacing: 2
                            Text { width: parent.width; elide: Text.ElideRight; text: line.entry.title; textFormat: Text.PlainText; color: Theme.text; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                            Text { width: parent.width; elide: Text.ElideRight; text: page.leftoverText(line.entry); color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
                        }
                        Text { id: amount; anchors { right: look.left; rightMargin: 14; verticalCenter: parent.verticalCenter } text: page.size(line.entry.size); color: Theme.textDim; font { family: Theme.font; pixelSize: Theme.textBody } }
                        IconButton { id: look; anchors { right: bin.left; rightMargin: 6; verticalCenter: parent.verticalCenter } icon: Icons.folder; tip: line.entry.path; onClicked: Qt.openUrlExternally(Theme.file(line.entry.path)) }
                        IconButton { id: bin; anchors { right: parent.right; verticalCenter: parent.verticalCenter } icon: Icons.trash; tip: qsTr("Put in the trash"); onClicked: page.clean([line.entry.path], page.size(line.entry.size), line.entry.saves, line.entry.title) }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Button { visible: page.leftovers.length > 5; kind: "text"; icon: left.open ? Icons.up : Icons.chevronDown; text: left.open ? qsTr("Show fewer") : qsTr("Show all %1").arg(page.leftovers.length); onClicked: left.open = !left.open }
                Item { Layout.fillWidth: true }
                Button {
                    visible: left.plain.length > 1
                    icon: Icons.trash
                    text: qsTr("Clear what can't hold saves")
                    onClicked: page.clean(left.plain.map(l => l.path), page.size(left.plain.reduce((s, l) => s + l.size, 0)), false, "")
                }
            }
        }

        Card {
            Layout.fillWidth: true
            visible: (page.found.games ?? []).length > 0
            title: qsTr("Games")
            subtitle: qsTr("%1 on this computer, with their Proton folders, mods and backups").arg((page.found.games ?? []).length)
            icon: Icons.games
            accent: Theme.blue
            lobes: 8; hoverLobes: 6
            Segmented {
                visible: page.drives.filter(d => d.games > 0).length > 1
                options: [{ label: qsTr("All drives"), value: "" }].concat(page.drives.filter(d => d.games > 0).map(d => ({ label: d.name, value: d.key })))
                current: page.drive
                onPicked: v => page.drive = v
            }
            Column {
                Layout.fillWidth: true
                spacing: 4
                Repeater {
                    model: page.everything ? page.games.length : Math.min(15, page.games.length)
                    onCountChanged: Qt.callLater(page.settle)
                    Rectangle {
                        id: row
                        required property int index
                        readonly property var entry: page.games[index] ?? ({ id: "", name: "", size: 0, files: 0 })
                        readonly property var move: page.storage.moving[entry.id]
                        property bool navigable: true
                        activeFocusOnTab: true
                        readonly property bool current: activeFocus && Input.device !== "mouse"
                        width: parent.width
                        height: 64
                        radius: Theme.radiusMedium
                        color: current ? Theme.primaryContainer : area.containsMouse ? Theme.surfaceHigh : "transparent"
                        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) page.gameMenu(entry.id, row) }
                        Keys.onEnterPressed: page.gameMenu(entry.id, row)
                        Keys.onPressed: event => { if (event.key === Qt.Key_Menu) { page.gameMenu(entry.id, row); event.accepted = true } }
                        Rectangle {
                            id: cover
                            readonly property string file: row.entry.id ? Library.get(row.entry.id).cover ?? "" : ""
                            anchors { left: parent.left; leftMargin: 8; verticalCenter: parent.verticalCenter }
                            width: 34; height: 51; radius: 6
                            color: Theme.surfaceHighest
                            Image { anchors.fill: parent; source: cover.file ? Theme.art(cover.file, 6) : ""; sourceSize: Qt.size(68, 102); asynchronous: true }
                            Icon { anchors.centerIn: parent; visible: !cover.file; path: Icons.controller; size: 18; color: Theme.textMuted }
                        }
                        Text {
                            id: title
                            anchors { left: cover.right; leftMargin: 14; top: parent.top; topMargin: 12 }
                            width: Math.min(implicitWidth, amount.x - x - 12)
                            text: row.entry.name
                            textFormat: Text.PlainText
                            color: Theme.text
                            elide: Text.ElideRight
                            font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium }
                        }
                        Text {
                            anchors { left: title.right; leftMargin: 10; right: amount.left; rightMargin: 12; baseline: title.baseline }
                            elide: Text.ElideRight
                            text: row.move ? qsTr("Moving to %1, %2 %").arg(row.move.to).arg(Math.floor(row.move.progress * 100))
                                : [["windows", qsTr("Proton folder %1")], ["mods", qsTr("mods %1")], ["backups", qsTr("backups %1")]].filter(k => row.entry[k[0]] > 1000000).map(k => k[1].arg(page.size(row.entry[k[0]]))).join("  ·  ")
                            color: row.current ? Theme.textDim : Theme.textMuted
                            font { family: Theme.font; pixelSize: Theme.textSmall }
                        }
                        Text { id: amount; anchors { right: parent.right; rightMargin: 14; top: parent.top; topMargin: 12 } text: page.size(row.entry.size); color: Theme.textDim; font { family: Theme.font; pixelSize: Theme.textBody } }
                        Rectangle {
                            anchors { left: cover.right; leftMargin: 14; right: parent.right; rightMargin: 14; bottom: parent.bottom; bottomMargin: 14 }
                            height: 8; radius: 4
                            color: Theme.surfaceHighest
                            Rectangle {
                                width: row.move ? Math.max(8, parent.width * row.move.progress) : Math.max(8, parent.width * row.entry.size / Math.max(1, page.games[0]?.size ?? 1)); height: 8; radius: 4
                                color: row.move ? Theme.green : row.index === 0 ? Theme.blue : Theme.tint(Theme.blue, 0.55)
                            }
                        }
                        MouseArea { id: area; anchors.fill: parent; acceptedButtons: Qt.LeftButton | Qt.RightButton; hoverEnabled: Input.device === "mouse"; cursorShape: Qt.PointingHandCursor; onClicked: page.gameMenu(row.entry.id, row) }
                    }
                }
            }
            Button { visible: page.games.length > 15; kind: "text"; icon: page.everything ? Icons.up : Icons.chevronDown; text: page.everything ? qsTr("Show fewer") : qsTr("Show all %1").arg(page.games.length); onClicked: page.everything = !page.everything }
        }
        Text {
            Layout.fillWidth: true
            visible: page.drives.length > 0
            text: qsTr("Sizes are what files take up on the disk. A drive with compression, as Btrfs can have, uses less than that.")
            color: Theme.textMuted
            wrapMode: Text.Wrap
            font { family: Theme.font; pixelSize: Theme.textSmall }
        }
    }
}
