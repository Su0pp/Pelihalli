import QtQuick
import QtQuick.Window

// Signing in to Epic Games or GOG: on their page in the browser, and back with a one-time code.
Dialog {
    id: root
    property string store: "epic"
    readonly property var account: Library.stores.accounts[store] ?? ({ state: "out" })
    readonly property bool working: account.state === "working"
    readonly property string name: Theme.sourceName(store)
    property bool opened_: false // the page
    width: 600
    title: qsTr("Sign in to %1").arg(name)
    initial: page

    function begin(s) { store = s; code.text = ""; opened_ = false; open() }
    function send() {
        if (Library.stores.signIn(store, code.text)) return
        wrong.visible = true
    }
    onAccountChanged: if (opened && account.state === "in") close()

    // Coming back from the browser with the right thing copied is enough
    Connections {
        target: Qt.application
        function onStateChanged() {
            if (root.opened && root.opened_ && !root.working && Qt.application.state === Qt.ApplicationActive) clipboard.restart()
        }
    }
    Timer { id: clipboard; interval: 250; onTriggered: if (root.opened && !root.working) Library.stores.signInFromClipboard(root.store) }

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

    Step { number: "1"; text: qsTr("Open the sign-in page of %1 and sign in there, in your browser.").arg(root.name) }
    Button { id: page; x: 42; kind: root.opened_ ? "tonal" : "filled"; icon: Icons.open; text: qsTr("Open the page"); enabled: !root.working; onClicked: { root.opened_ = true; wrong.visible = false; Library.stores.openSignIn(root.store) } }
    Step {
        number: "2"
        text: root.store === "epic" ? qsTr("You end up on a plain page with a few lines of text. Select all of it (Ctrl+A) and copy it (Ctrl+C).")
                                    : qsTr("You end up on an empty page. Copy its whole address from the address bar.")
    }
    Step { number: "3"; text: qsTr("Come back here. If it isn't picked up by itself, paste it below.") }
    Row {
        x: 42
        width: parent.width - 42
        spacing: 8
        TextEntry {
            id: code
            width: parent.width - go.width - 8
            icon: Icons.key
            placeholder: root.store === "epic" ? qsTr("The text or the authorizationCode in it") : qsTr("The address or the code in it")
            onEdited: wrong.visible = false
            onAccepted: root.send()
        }
        Button { id: go; height: 48; kind: "filled"; text: root.working ? qsTr("Signing in…") : qsTr("Sign in"); enabled: !root.working && code.text.trim() !== ""; onClicked: root.send() }
    }
    Text {
        id: wrong
        x: 42
        width: parent.width - 42
        visible: false
        text: root.store === "epic" ? qsTr("There's no code in that. If the page says “authorizationCode”: null, sign in to Epic Games in the browser first and open the page again.")
                                    : qsTr("There's no code in that. The address starts with embed.gog.com/on_login_success.")
        color: Theme.yellow
        wrapMode: Text.Wrap
        font { family: Theme.font; pixelSize: Theme.textSmall }
    }
    Button { anchors.right: parent.right; kind: "text"; text: qsTr("Cancel"); onClicked: root.close() }
}
