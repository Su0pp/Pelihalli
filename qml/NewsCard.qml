import QtQuick

// The latest posts about a game by its makers.
Rectangle {
    id: card
    property string gameId
    readonly property var all: gameId === "" ? [] : Library.news.of(gameId, Library.news.revision + Library.online.revision)
    readonly property int fresh: all.filter(p => p.fresh).length
    signal opened(string key)
    visible: all.length > 0
    implicitHeight: body.implicitHeight + 34
    radius: Theme.radiusXL
    color: Theme.surface
    border { width: 1; color: Theme.outlineDim }
    Column {
        id: body
        x: 12; y: 22
        width: parent.width - 24
        spacing: 4
        Item {
            x: 12
            width: parent.width - 24
            height: title.height + 8
            Text { id: title; text: qsTr("News"); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textTitle; weight: Font.Medium } }
            Text {
                anchors { right: parent.right; baseline: title.baseline }
                visible: card.fresh > 0
                text: card.fresh === 1 ? qsTr("1 since you last played") : qsTr("%1 since you last played").arg(card.fresh)
                color: Theme.blue
                font { family: Theme.font; pixelSize: Theme.textSmall }
            }
        }
        Repeater {
            model: Math.min(3, card.all.length)
            Rectangle {
                id: row
                required property int index
                readonly property var post: card.all[index] ?? ({ title: "" })
                property bool navigable: true
                activeFocusOnTab: true
                width: body.width
                height: 60
                radius: Theme.radiusLarge
                color: area.containsMouse ? Theme.surfaceHighest : "transparent"
                FocusRing { target: row }
                Keys.onReturnPressed: event => { if (!event.isAutoRepeat) card.opened(post.key) }
                Keys.onEnterPressed: card.opened(post.key)
                Keys.onSpacePressed: event => { if (!event.isAutoRepeat) card.opened(post.key) }
                Rectangle { x: 12; anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: 4; color: Theme.blue; visible: !!row.post.fresh }
                Column {
                    anchors { left: parent.left; leftMargin: card.fresh ? 34 : 12; right: mark.visible ? mark.left : parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    spacing: 1
                    Text { width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; text: row.post.title; color: Theme.text; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                    Text { width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; text: [Theme.when(row.post.date ?? 0), row.post.about].filter(t => t).join("  ·  "); color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
                }
                PatchTag { id: mark; visible: !!row.post.patch; anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter } }
                MouseArea { id: area; anchors.fill: parent; hoverEnabled: Input.device === "mouse"; cursorShape: Qt.PointingHandCursor; onClicked: card.opened(row.post.key) }
            }
        }
    }
}
