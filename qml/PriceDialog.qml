import QtQuick

// The price that's low enough for a game on the wishlist.
Dialog {
    id: root
    property var wish: ({ name: "" })
    readonly property real value: Number(entry.text.trim().replace(",", ".").replace(/[^0-9.]/g, ""))
    width: 480
    title: qsTr("Tell me at a price")
    initial: entry
    function ask(w) { wish = w; entry.text = w.target > 0 ? String(w.target) : ""; open() }
    function set(v) { Library.deals.setTarget(wish.key, v); close() }

    Text {
        width: parent.width
        wrapMode: Text.Wrap
        text: root.wish.name + (root.wish.price ? "\n" + (root.wish.low ? qsTr("%1 now, %2 at its lowest").arg(root.wish.price).arg(root.wish.low) : qsTr("%1 now").arg(root.wish.price)) : "")
        textFormat: Text.PlainText
        color: Theme.textDim
        lineHeight: 1.3
        font { family: Theme.font; pixelSize: Theme.textBody }
    }
    TextEntry { id: entry; width: parent.width; icon: Icons.bell; placeholder: qsTr("When it costs this much or less"); onAccepted: if (root.value > 0) root.set(root.value) }
    Row {
        anchors.right: parent.right
        spacing: 8
        Button { kind: "text"; text: qsTr("Cancel"); onClicked: root.close() }
        Button { visible: root.wish.target > 0; text: qsTr("At its lowest price"); onClicked: root.set(0) }
        Button { kind: "filled"; text: qsTr("Save"); enabled: root.value > 0; onClicked: root.set(root.value) }
    }
}
