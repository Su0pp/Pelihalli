import QtQuick

// Marks a post that lists what an update changed.
Rectangle {
    width: words.implicitWidth + 16
    height: 22
    radius: 11
    color: Theme.tint(Theme.cyan, 0.18)
    Text { id: words; anchors.centerIn: parent; text: qsTr("Patch notes"); color: Theme.cyan; font { family: Theme.font; pixelSize: Theme.textSmall; weight: Font.Medium } }
}
