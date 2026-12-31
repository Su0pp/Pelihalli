import QtQuick
import QtQuick.Effects

// A picture from the internet with rounded corners, and a quiet placeholder until it's there.
Item {
    id: root
    property alias source: image.source
    property alias fillMode: image.fillMode
    property real sourceWidth: 720
    property real sourceHeight: 0 // as well, for one that has to fill a square however wide it is
    property real radius: Theme.radiusLarge
    readonly property bool ready: image.status === Image.Ready
    signal failed()

    Rectangle {
        anchors.fill: parent
        radius: root.radius
        color: Theme.surfaceHighest
        visible: !root.ready || image.fillMode === Image.PreserveAspectFit
        Icon { anchors.centerIn: parent; visible: !root.ready; path: Icons.image; size: 24; color: Theme.textFaint }
    }
    Image {
        id: image
        onStatusChanged: if (status === Image.Error) root.failed()
        anchors.fill: parent
        asynchronous: true
        fillMode: Image.PreserveAspectCrop
        sourceSize: root.sourceHeight > 0 ? Qt.size(root.sourceWidth, root.sourceHeight) : Qt.size(root.sourceWidth, -1)
        visible: false
    }
    Rectangle { id: shape; anchors.fill: parent; radius: root.radius; visible: false; layer.enabled: true }
    MultiEffect {
        anchors.fill: parent
        visible: root.ready
        source: image
        maskEnabled: true
        maskSource: shape
        maskThresholdMin: 0.5
        maskSpreadAtMin: 1
    }
}
