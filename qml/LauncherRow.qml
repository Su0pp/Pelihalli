import QtQuick

// The EA app, Ubisoft Connect or Battle.net in Settings.
SettingRow {
    id: root
    property string launcher
    readonly property var now: Library.launchers.list[launcher]
    readonly property string entry: launcher + ":launcher"
    readonly property bool open: now.state === "ready" && !!Library.get(entry, Library.revision).state
    signal setUp()
    signal remove()
    signal listGames()

    icon: Theme.sourceIcon(launcher)
    title: now.name
    description: now.state === "downloading" ? qsTr("Downloading its installer, %1 %").arg(Math.round(now.progress * 100))
               : now.state === "installing" ? qsTr("Installing. The first time, Proton is downloaded too. If a window opens, go through it.")
               : now.state !== "ready" ? qsTr("Not set up")
               : open ? qsTr("Open. Games installed in its window show up in the library within a minute.")
               : now.lists ? qsTr("Set up. “My games” lists what you own there, to install from the library.") : qsTr("Set up. What you own there is listed once you've signed in.")
    Row {
        spacing: 8
        Button { visible: root.now.state === "none"; icon: Icons.download; text: qsTr("Set up"); onClicked: root.setUp() }
        Button { visible: root.now.state === "downloading" || root.now.state === "installing"; icon: Icons.stop; text: qsTr("Stop"); onClicked: Library.launchers.cancel(root.launcher) }
        Button { visible: root.now.state === "ready" && root.now.lists; kind: "text"; icon: Icons.refresh; text: root.now.listing ? qsTr("Looking…") : qsTr("My games"); enabled: !root.now.listing; onClicked: root.listGames() }
        Button { visible: root.now.state === "ready" && !root.open; icon: Icons.open; text: qsTr("Open"); onClicked: Library.play(root.entry) }
        Button { visible: root.open; icon: Icons.stop; text: qsTr("Close"); onClicked: Library.stop(root.entry) }
        Button { visible: root.now.state === "ready" && !root.open; kind: "text"; text: qsTr("Remove"); onClicked: root.remove() }
    }
}
