import QtQuick
import QtQuick.Window

// The games you own at EA or Battle.net: shown by their site to your browser, and copied from there.
Dialog {
    id: root
    property string launcher: "ea"
    readonly property bool ea: launcher === "ea"
    readonly property string name: Theme.sourceName(launcher)
    readonly property bool working: !!Library.launchers.list[launcher].listing
    property bool looked: false // at the page
    width: 600
    title: qsTr("Your %1 games").arg(name)
    initial: site

    function begin(l) { launcher = l; code.text = ""; looked = false; wrong.visible = false; open() }
    function send() { if (Library.launchers.takeList(launcher, code.text)) close(); else wrong.visible = true }

    // Coming back from the browser with the right thing copied is enough
    Connections {
        target: Qt.application
        function onStateChanged() { if (root.opened && root.looked && Qt.application.state === Qt.ApplicationActive) clipboard.restart() }
    }
    Timer { id: clipboard; interval: 250; onTriggered: if (root.opened && Library.launchers.takeListFromClipboard(root.launcher)) root.close() }

    component Step: Row {
        property string number
        property alias text: words.text
        width: parent.width
        spacing: 14
        Rectangle {
            width: 28; height: 28; radius: 14
            color: Theme.primaryContainer
            Text { anchors.centerIn: parent; text: number; color: Theme.primaryContainerText; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
        }
        Text {
            id: words
            width: parent.width - 42
            topPadding: 4
            color: Theme.textDim
            wrapMode: Text.Wrap
            lineHeight: 1.2
            font { family: Theme.font; pixelSize: Theme.textBody }
        }
    }

    Step { number: "1"; text: qsTr("Sign in on the site of %1, in your browser. Skip this if you already are.").arg(root.ea ? "EA" : root.name) }
    Button { id: site; x: 42; icon: Icons.login; text: qsTr("Open the site"); onClicked: Library.launchers.openSite(root.launcher) }
    Step { number: "2"; text: qsTr("Open this page. It has only a few lines of text or a table on it: select everything (Ctrl+A) and copy it (Ctrl+C). In Firefox and Zen, press Copy at the top instead.") }
    Button { x: 42; kind: "filled"; icon: Icons.open; text: qsTr("Open the page"); onClicked: { root.looked = true; wrong.visible = false; Library.launchers.openList(root.launcher) } }
    Step { number: "3"; text: qsTr("Come back here. If it isn't picked up by itself, paste it below.") }
    Row {
        x: 42
        width: parent.width - 42
        spacing: 8
        TextEntry {
            id: code
            width: parent.width - go.width - 8
            icon: Icons.key
            secret: root.ea
            placeholder: qsTr("What you copied")
            onEdited: wrong.visible = false
            onAccepted: root.send()
        }
        Button { id: go; height: 48; kind: "filled"; text: qsTr("Use it"); enabled: !root.working && code.text.trim() !== ""; onClicked: root.send() }
    }
    Text {
        id: wrong
        x: 42
        width: parent.width - 42
        visible: false
        text: qsTr("There are no games in that. If the page mentions “login_required” or an error, sign in on the site first and open the page again.")
        color: Theme.yellow
        wrapMode: Text.Wrap
        font { family: Theme.font; pixelSize: Theme.textSmall }
    }
    Text {
        width: parent.width
        text: root.ea ? qsTr("What you copy is a pass to your EA account that lasts a few hours. Pelihalli uses it once to ask EA for your games, doesn't keep it, and clears it from the clipboard. Don't paste it anywhere else.")
                      : qsTr("What you copy is the list itself. Pelihalli doesn't get access to your account.")
        color: Theme.textMuted
        wrapMode: Text.Wrap
        font { family: Theme.font; pixelSize: Theme.textSmall }
    }
    Button { anchors.right: parent.right; kind: "text"; text: qsTr("Cancel"); onClicked: root.close() }
}
