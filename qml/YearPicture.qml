import QtQuick

// The year as a picture to keep or send to somebody.
Dialog {
    id: root
    property var year: ({})
    readonly property var games: (year.games ?? []).slice(0, 5)
    signal saved(string path)
    signal failed()
    width: 560
    title: qsTr("%1 as a picture").arg(year.year ?? "")
    initial: save
    function show(data) { year = data; open() }

    Item {
        anchors.horizontalCenter: parent.horizontalCenter
        width: card.width * card.scale
        height: card.height * card.scale
        Rectangle {
            id: card
            transformOrigin: Item.TopLeft
            scale: Math.min(1, (root.maxHeight - 190) / height)
            width: 480
            height: 640
            radius: 0
            color: Theme.bg
            clip: true
            Image {
                width: parent.width; height: 300
                source: root.games.length && Library.get(root.games[0].id).hero ? Theme.art(Library.get(root.games[0].id).hero, 0) : ""
                sourceSize: Qt.size(960, 600)
                fillMode: Image.PreserveAspectCrop
                opacity: 0.7
            }
            Rectangle {
                width: parent.width; height: 301
                gradient: Gradient { GradientStop { position: 0.2; color: Theme.tint(Theme.bg, 0.1) } GradientStop { position: 1; color: Theme.bg } }
            }
            Column {
                x: 32; y: 120
                width: parent.width - 64
                spacing: 4
                Text { text: root.year.year ?? ""; color: Theme.blue; font { family: Theme.font; pixelSize: 76; weight: Font.Bold } }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: [root.year.seconds > 0 ? Theme.duration(root.year.seconds) : "", root.year.played === 1 ? qsTr("1 game") : qsTr("%1 games").arg(root.year.played ?? 0),
                           root.year.achievements ? qsTr("%1 achievements").arg(root.year.achievements) : ""].filter(t => t).join("  ·  ")
                    color: Theme.text
                    font { family: Theme.font; pixelSize: 20; weight: Font.Medium }
                }
                Item { width: 1; height: 14 }
                Repeater {
                    model: root.games
                    Row {
                        id: line
                        required property var modelData
                        required property int index
                        readonly property string file: Library.get(modelData.id).cover ?? ""
                        spacing: 14
                        height: 62
                        Text { anchors.verticalCenter: parent.verticalCenter; width: 22; text: line.index + 1; color: line.index === 0 ? Theme.yellow : Theme.textMuted; font { family: Theme.font; pixelSize: 20; weight: Font.DemiBold } }
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 36; height: 54; radius: 6; color: Theme.surfaceHighest
                            Image { anchors.fill: parent; source: line.file ? Theme.art(line.file, 6) : ""; sourceSize: Qt.size(108, 162) }
                        }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 320
                            Text { width: parent.width; text: line.modelData.name; textFormat: Text.PlainText; elide: Text.ElideRight; color: Theme.text; font { family: Theme.font; pixelSize: 17; weight: Font.Medium } }
                            Text { width: parent.width; text: line.modelData.seconds > 0 ? Theme.duration(line.modelData.seconds) : line.modelData.achievements ? qsTr("%1 achievements").arg(line.modelData.achievements) : ""; visible: text !== ""; color: Theme.textMuted; font { family: Theme.font; pixelSize: 13 } }
                        }
                    }
                }
            }
            Text { anchors { right: parent.right; bottom: parent.bottom; margins: 22 } text: "Pelihalli"; color: Theme.textMuted; font { family: Theme.font; pixelSize: 14; weight: Font.Medium } }
        }
    }
    Row {
        anchors.right: parent.right
        spacing: 8
        Button { kind: "text"; text: qsTr("Close"); onClicked: root.close() }
        Button {
            id: save
            kind: "filled"
            icon: Icons.image
            text: qsTr("Save to Pictures")
            onClicked: {
                const path = Library.picturesFolder() + "/Pelihalli " + root.year.year + ".png"
                if (!card.grabToImage(r => { if (r.saveToFile(path)) root.saved(path); else root.failed(); root.close() }, Qt.size(1440, 1920))) root.failed()
            }
        }
    }
}
