import QtQuick

// How long a game takes, next to how long it has been played.
Rectangle {
    id: card
    property string gameId
    property real played: 0
    readonly property var times: gameId === "" ? ({}) : Library.beats.of(gameId, Library.beats.revision)
    readonly property var parts: [
        { label: qsTr("The story"), seconds: times.story ?? 0, color: Theme.blue },
        { label: qsTr("With extras"), seconds: times.extras ?? 0, color: Theme.purple },
        { label: qsTr("Everything"), seconds: times.all ?? 0, color: Theme.green }].filter(p => p.seconds > 0)
    readonly property real most: Math.max(played, ...parts.map(p => p.seconds), 1)
    visible: parts.length > 0
    implicitHeight: body.implicitHeight + 44
    radius: Theme.radiusXL
    color: Theme.surface
    border { width: 1; color: Theme.outlineDim }
    Column {
        id: body
        x: 24; y: 22
        width: parent.width - 48
        spacing: 16
        Item {
            width: parent.width
            height: title.height
            Text { id: title; text: qsTr("Time to beat"); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textTitle; weight: Font.Medium } }
            Text {
                anchors { right: parent.right; baseline: title.baseline }
                text: card.times.count > 1 ? qsTr("from %1 answers on IGDB").arg(card.times.count) : qsTr("from players on IGDB")
                color: Theme.textMuted
                font { family: Theme.font; pixelSize: Theme.textSmall }
            }
        }
        Row {
            width: parent.width
            Repeater {
                model: card.parts
                Column {
                    required property var modelData
                    width: body.width / 3
                    spacing: 2
                    Row {
                        spacing: 8
                        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 10; height: 10; radius: 5; color: modelData.color }
                        Text { text: modelData.label; color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
                    }
                    Text { text: Theme.duration(modelData.seconds); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textHeadline; weight: Font.Medium } }
                }
            }
        }
        Item {
            width: parent.width
            height: 16
            Rectangle {
                id: track
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width
                height: 8; radius: 4
                color: Theme.surfaceHighest
                Rectangle { visible: card.played > 0; width: Math.max(height, parent.width * card.played / card.most); height: parent.height; radius: 4; color: Theme.textMuted }
            }
            Repeater {
                model: card.parts
                Rectangle {
                    required property var modelData
                    x: Math.min(track.width - width, track.width * modelData.seconds / card.most - width / 2)
                    width: 6; height: 16; radius: 3
                    color: modelData.color
                    border { width: 1; color: Theme.surface }
                }
            }
        }
        Text {
            visible: card.played > 0
            text: qsTr("You've played %1").arg(Theme.duration(card.played))
            color: Theme.textDim
            font { family: Theme.font; pixelSize: Theme.textSmall }
        }
    }
}
