import QtQuick
import Qt.labs.platform as Platform

// The icon in the system tray: the games played last, and the parts of Pelihalli.
Platform.SystemTrayIcon {
    id: root
    required property var host // TrayHost
    property var recent: [] // [{ id, name }]
    signal play(string id)
    signal show()
    signal go(int page)
    signal couch()

    component Recent: Platform.MenuItem {
        property int n
        visible: n < root.recent.length
        text: visible ? root.host.menuText(root.recent[n].name) : ""
        onTriggered: root.play(root.recent[n].id)
    }

    visible: true
    tooltip: "Pelihalli"
    icon.name: "pelihalli"
    icon.source: "qrc:/data/pelihalli.svg"
    onActivated: reason => { if (reason !== Platform.SystemTrayIcon.Context) root.show() }

    menu: Platform.Menu {
        Recent { n: 0 }
        Recent { n: 1 }
        Recent { n: 2 }
        Recent { n: 3 }
        Recent { n: 4 }
        Platform.MenuSeparator { visible: root.recent.length > 0 }
        Platform.MenuItem { text: qsTr("Library"); onTriggered: root.go(0) }
        Platform.MenuItem { text: qsTr("Couch mode"); onTriggered: root.couch() }
        Platform.MenuItem { text: qsTr("Settings"); onTriggered: root.go(7) }
        Platform.MenuSeparator {}
        Platform.MenuItem { text: qsTr("Exit Pelihalli"); onTriggered: Qt.exit(0) }
    }
}
