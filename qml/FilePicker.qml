import QtQuick
import QtQuick.Dialogs

// Asks for a file: the desktop's own dialog with a mouse or keyboard, Qt's where there is none, and
// a built-in list with a controller and in couch mode, as another window would open behind that.  pick(title, kinds, startFile, path => …) and
// pickFolder(title, start, path => …)
Item {
    id: root
    property var done: null
    property var kinds: []
    property string folder
    property var entries: []
    property bool folders: false
    property bool builtIn: false
    readonly property bool here: builtIn || Input.device === "gamepad"
    property var instead: null // when the desktop has no dialog

    function pickFolder(title, start, callback) {
        done = callback
        kinds = []
        folders = true
        if (here) {
            list.title = title
            go(FileBrowser.folderOf(start + "/x"))
            list.open()
        } else {
            const at = FileBrowser.folderOf(start + "/x")
            instead = () => {
                systemFolder.title = title
                systemFolder.currentFolder = "file://" + encodeURI(at)
                systemFolder.open()
            }
            portal.ask(title, true, at, "", [])
        }
    }
    function pick(title, extensions, start, callback, label) {
        const about = label ?? qsTr("Pictures")
        done = callback
        folders = false
        kinds = extensions
        if (here) {
            list.title = title
            go(FileBrowser.folderOf(start))
            list.open()
        } else {
            const at = FileBrowser.folderOf(start)
            instead = () => {
                system.title = title
                system.nameFilters = extensions.length
                    ? ["%1 (%2)".arg(about).arg(extensions.map(e => "*." + e).join(" "))] : [qsTr("All files (*)")]
                system.currentFolder = "file://" + encodeURI(at)
                system.open()
            }
            portal.ask(title, false, at, about, extensions)
        }
    }
    function go(path) {
        folder = path
        const up = FileBrowser.parentOf(path)
        entries = (up !== path ? [{ name: "..", path: up, dir: true }] : []).concat(FileBrowser.list(path, kinds).filter(e => e.dir || !folders))
        view.currentIndex = up !== path && entries.length > 1 ? 1 : 0 // past "Up"
        view.positionViewAtBeginning()
    }
    function choose(entry) {
        if (entry.dir) { go(entry.path); return }
        list.close()
        done(entry.path)
    }

    Portal {
        id: portal
        onChosen: path => root.done(path)
        onMissing: root.instead()
    }
    FileDialog {
        id: system
        onAccepted: root.done(decodeURIComponent(selectedFile.toString().replace(/^file:\/\//, "")))
    }

    FolderDialog {
        id: systemFolder
        onAccepted: root.done(decodeURIComponent(selectedFolder.toString().replace(/^file:\/\//, "")))
    }

    Dialog {
        id: list
        width: 640
        initial: view

        Flow {
            width: parent.width
            spacing: 8
            Repeater {
                model: list.visible ? FileBrowser.places() : []
                Button { text: modelData.name; icon: Icons.folder; onClicked: { root.go(modelData.path); view.forceActiveFocus() } }
            }
        }
        Text {
            width: parent.width
            text: root.folder
            color: Theme.textMuted
            elide: Text.ElideMiddle
            font { family: Theme.font; pixelSize: Theme.textSmall }
        }
        ListView {
            id: view
            property bool navigable: true
            property Item navItem: currentItem
            width: parent.width
            height: Math.min(420, list.maxHeight - 240)
            clip: true
            model: root.entries
            boundsBehavior: Flickable.StopAtBounds
            highlightMoveDuration: 100
            WheelScroll { flickable: view }
            Keys.onReturnPressed: event => { if (!event.isAutoRepeat && currentIndex >= 0) root.choose(root.entries[currentIndex]) }
            Keys.onPressed: event => {
                if (event.key === Qt.Key_PageDown) currentIndex = Math.min(count - 1, currentIndex + 8)
                else if (event.key === Qt.Key_PageUp) currentIndex = Math.max(0, currentIndex - 8)
                else return
                event.accepted = true
            }
            delegate: Rectangle {
                id: entry
                required property var modelData
                required property int index
                readonly property bool current: ListView.isCurrentItem && view.activeFocus && Input.device !== "mouse"
                width: view.width
                height: 44
                radius: Theme.radiusMedium
                color: current ? Theme.primaryContainer : hover.containsMouse ? Theme.surfaceHighest : "transparent"
                Icon {
                    id: kind
                    anchors { left: parent.left; leftMargin: 14; verticalCenter: parent.verticalCenter }
                    path: entry.modelData.name === ".." ? Icons.arrowUp : entry.modelData.dir ? Icons.folder : Icons.file
                    size: 20
                    color: entry.modelData.dir ? Theme.blue : Theme.textMuted
                }
                Text {
                    anchors { left: kind.right; leftMargin: 12; right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
                    text: entry.modelData.name === ".." ? qsTr("Up") : entry.modelData.name
                    color: Theme.text
                    elide: Text.ElideMiddle
                    font { family: Theme.font; pixelSize: Theme.textBody }
                }
                MouseArea { id: hover; anchors.fill: parent; hoverEnabled: Input.device === "mouse"; onClicked: root.choose(entry.modelData) }
            }
        }
        Button {
            anchors.right: parent.right
            visible: root.folders
            kind: "filled"
            text: qsTr("Use this folder")
            onClicked: { list.close(); root.done(root.folder) }
        }
    }
}
