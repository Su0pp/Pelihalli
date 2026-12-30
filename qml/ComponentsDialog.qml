import QtQuick

// Installs Windows components into a game's prefix with winetricks.
Dialog {
    id: root
    property string gameId
    title: qsTr("Install Windows components")
    initial: names
    function ask(id, wanted) { gameId = id; names.text = wanted ?? ""; open() }
    function run() {
        if (names.text.trim() === "") return
        Library.runInPrefix(gameId, "winetricks " + names.text.trim())
        close()
    }
    Text {
        width: parent.width
        text: qsTr("Names as winetricks knows them, with spaces between. Common ones are vcrun2022 (Visual C++), corefonts and d3dcompiler_47.")
        color: Theme.textMuted
        wrapMode: Text.Wrap
        lineHeight: 1.2
        font { family: Theme.font; pixelSize: Theme.textBody }
    }
    TextEntry { id: names; width: parent.width; placeholder: "vcrun2022 corefonts"; onAccepted: install.forceActiveFocus(Qt.TabFocusReason) }
    Row {
        anchors.right: parent.right
        spacing: 8
        Button { kind: "text"; text: qsTr("Cancel"); onClicked: root.close() }
        Button { id: install; kind: "filled"; text: qsTr("Install"); enabled: names.text.trim() !== ""; onClicked: root.run() }
    }
}
