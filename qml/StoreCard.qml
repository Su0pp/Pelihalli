import QtQuick
import QtQuick.Layouts

// A store in Settings: signing in and out, and looking for games again.
Card {
    id: root
    property string store
    readonly property var account: Library.stores.accounts[store] ?? ({ state: "out" })
    property string about: qsTr("Install, update and play them here. The list is refreshed when Pelihalli starts.")
    property string before: qsTr("Sign in on the store's own page, in your browser. Pelihalli never sees your password.")
    signal signIn()

    Layout.fillWidth: true
    title: Theme.sourceName(store)
    subtitle: account.state === "working" ? qsTr("Signing in…") : account.state === "in" ? account.name === title ? qsTr("Signed in") : qsTr("Signed in as %1").arg(account.name) : qsTr("Not signed in")
    icon: Theme.sourceIcon(store)

    SettingRow {
        title: qsTr("Your games")
        description: root.account.state === "in" ? root.about : root.before
        Row {
            spacing: 8
            Button { visible: root.account.state === "in"; icon: Icons.refresh; text: root.account.listing ? qsTr("Looking…") : qsTr("Refresh"); enabled: !root.account.listing; onClicked: Library.stores.refresh(root.store) }
            Button { visible: root.account.state === "in"; kind: "text"; icon: Icons.logout; text: qsTr("Sign out"); onClicked: Library.stores.signOut(root.store) }
            Button { visible: root.account.state !== "in"; enabled: root.account.state === "out"; icon: Icons.login; text: qsTr("Sign in"); onClicked: root.signIn() }
        }
    }
}
