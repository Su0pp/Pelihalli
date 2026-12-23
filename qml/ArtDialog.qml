import QtQuick

// Choosing a game's cover, background or logo.
Dialog {
    id: root
    property string gameId
    property string kind: "cover"
    property FilePicker picker
    readonly property var game: Library.get(gameId, Library.revision)
    signal chooseGame(string id)
    readonly property var online: Library.online
    readonly property var found: online.pictures
    readonly property var list: found.kind === kind ? found.list ?? [] : []
    readonly property var shape: ({ cover: [150, 225], hero: [390, 126], logo: [260, 120] })[kind]
    width: Math.min(parent ? parent.width - 80 : 900, 900)
    title: qsTr("Artwork for %1").arg(game.name ?? "")

    function choose(id) { gameId = id; show("cover"); open() }
    function show(k) { kind = k; scroller.contentY = 0; online.searchPictures(gameId, k) }
    function reload() { show(kind) }
    function use(url) { online.usePicture(gameId, kind, url); close() }

    Row {
        width: parent.width
        spacing: 8
        Segmented {
            id: kinds
            options: [{ label: qsTr("Cover"), value: "cover" }, { label: qsTr("Background"), value: "hero" }, { label: qsTr("Logo"), value: "logo" }]
            current: root.kind
            onPicked: v => root.show(v)
        }
        Item { width: parent.width - kinds.width - buttons.width - 16; height: 1 }
        Row {
            id: buttons
            spacing: 8
            Button {
                icon: Icons.folder
                text: qsTr("From a file")
                onClicked: root.picker.pick(qsTr("Choose a picture"), ["png", "jpg", "jpeg", "webp"], "", p => { root.online.useFile(root.gameId, root.kind, p); root.close() })
            }
            Button {
                kind: "text"
                icon: Icons.refresh
                text: qsTr("Default")
                onClicked: { root.online.resetPicture(root.gameId, root.kind); root.close() }
            }
        }
    }
    // SteamGridDB sometimes has several games of nearly the same name
    Row {
        width: parent.width
        spacing: 12
        visible: root.online.hasGridKey
        Button { id: other; icon: Icons.search; text: qsTr("Choose the game"); onClicked: root.chooseGame(root.gameId) }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, parent.width - other.width - 12)
            text: root.game.gridName ? qsTr("From SteamGridDB's “%1”").arg(root.game.gridName) : qsTr("The game on SteamGridDB is found automatically")
            color: Theme.textMuted
            elide: Text.ElideRight
            font { family: Theme.font; pixelSize: Theme.textBody }
        }
    }
    Flickable {
        id: scroller
        width: parent.width
        height: Math.min(500, root.maxHeight - 326)
        contentHeight: flow.implicitHeight + 100
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        WheelScroll { flickable: scroller }
        Flow {
            id: flow
            x: 6; y: 6
            width: parent.width - 12
            spacing: 14
            Repeater {
                model: root.list
                Item {
                    id: cell
                    required property var modelData
                    property bool navigable: true
                    width: root.shape[0]
                    height: root.shape[1] + 24
                    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) root.use(modelData.url) }
                    Keys.onEnterPressed: root.use(modelData.url)
                    NetImage {
                        id: picture
                        width: parent.width
                        height: root.shape[1]
                        source: cell.modelData.thumb
                        fillMode: root.kind === "logo" ? Image.PreserveAspectFit : Image.PreserveAspectCrop
                        scale: ma.containsMouse ? 1.02 : 1
                        Behavior on scale { NumberAnimation { duration: Theme.fast } }
                        FocusRing { target: cell }
                    }
                    Text {
                        anchors { top: picture.bottom; topMargin: 6 }
                        width: parent.width
                        text: cell.modelData.about
                        color: Theme.textFaint
                        elide: Text.ElideRight
                        font { family: Theme.font; pixelSize: Theme.textSmall }
                    }
                    MouseArea { id: ma; anchors.fill: parent; hoverEnabled: Input.device === "mouse"; cursorShape: Qt.PointingHandCursor; onClicked: root.use(cell.modelData.url) }
                }
            }
            Button { visible: !!root.found.more; text: qsTr("More"); icon: Icons.chevronDown; onClicked: root.online.searchPictures(root.gameId, root.kind, true) }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            y: root.list.length ? flow.implicitHeight + 24 : 80
            width: Math.min(parent.width, 460)
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: root.found.state === "loading" ? qsTr("Looking for pictures…")
                : root.found.state === "failed" ? qsTr("The pictures couldn't be loaded. Try again later.")
                : !root.online.hasGridKey ? qsTr("Add a free SteamGridDB key in Settings to choose from pictures made by its users.")
                : root.list.length === 0 ? qsTr("No pictures found") : ""
            color: Theme.textMuted
            font { family: Theme.font; pixelSize: Theme.textBody }
        }
    }
    Row {
        anchors.right: parent.right
        Button { kind: "text"; text: qsTr("Close"); onClicked: root.close() }
    }
}
