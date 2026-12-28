import QtQuick

// What's in a bundle, and which of it is owned already.
Dialog {
    id: root
    property var bundle: ({ title: "", tiers: [] })
    width: 640
    title: bundle.title
    initial: go
    function show(b) { bundle = b; scroller.contentY = 0; open() }

    Flickable {
        id: scroller
        property bool navigable: contentHeight > height
        width: parent.width
        height: Math.min(contentHeight, root.maxHeight - 220)
        contentHeight: tiers.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        FocusRing { target: scroller; radius: Theme.radiusMedium }
        WheelScroll { flickable: scroller }
        Keys.onPressed: event => {
            const by = event.key === Qt.Key_Down ? 80 : event.key === Qt.Key_Up ? -80 : 0, most = contentHeight - height
            if (!by || by > 0 && contentY >= most || by < 0 && contentY <= 0) return
            contentY = Math.max(0, Math.min(most, contentY + by))
            event.accepted = true
        }
        Column {
            id: tiers
            width: parent.width
            spacing: 18
            Repeater {
                model: root.bundle.tiers
                Column {
                    id: tier
                    required property var modelData
                    width: tiers.width
                    spacing: 6
                    Text { text: tier.modelData.choose ? qsTr("Any %1 for %2").arg(tier.modelData.choose).arg(tier.modelData.price) : tier.modelData.price; color: Theme.blue; font { family: Theme.font; pixelSize: Theme.textTitle; weight: Font.Medium } }
                    Repeater {
                        model: tier.modelData.games
                        Row {
                            id: line
                            required property var modelData
                            spacing: 10
                            Icon { anchors.verticalCenter: parent.verticalCenter; path: line.modelData.owned ? Icons.check : line.modelData.wished ? Icons.heart : Icons.controller; size: 16; color: line.modelData.owned ? Theme.textMuted : line.modelData.wished ? Theme.green : Theme.textDim }
                            Text {
                                width: tiers.width - 40
                                text: line.modelData.title + (line.modelData.owned ? "  ·  " + qsTr("you have it") : line.modelData.wished ? "  ·  " + qsTr("on your wishlist") : "")
                                textFormat: Text.PlainText
                                color: line.modelData.owned ? Theme.textMuted : Theme.text
                                elide: Text.ElideRight
                                font { family: Theme.font; pixelSize: Theme.textBody }
                            }
                        }
                    }
                }
            }
        }
    }
    Text { width: parent.width; text: qsTr("From GG.deals. Games are matched by name, so another edition may count as missing."); color: Theme.textMuted; wrapMode: Text.Wrap; font { family: Theme.font; pixelSize: Theme.textSmall } }
    Row {
        anchors.right: parent.right
        spacing: 8
        Button { kind: "text"; text: qsTr("Close"); onClicked: root.close() }
        Button { id: go; kind: "filled"; icon: Icons.open; text: root.bundle.url ? qsTr("Open on GG.deals") : qsTr("GG.deals' bundles"); onClicked: { Qt.openUrlExternally(root.bundle.url || "https://gg.deals/bundles/"); root.close() } }
    }
}
