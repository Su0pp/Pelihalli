import QtQuick
import QtQuick.Shapes

// A 24×24 SVG path drawn at any size and colour.
Item {
    id: root
    property string path
    property color color: Theme.text
    property real size: 24

    implicitWidth: size
    implicitHeight: size

    Shape {
        width: 24
        height: 24
        anchors.centerIn: parent
        scale: root.size / 24
        layer.enabled: true
        layer.samples: 4
        layer.smooth: true
        layer.textureSize: Qt.size(Math.ceil(root.size * 2), Math.ceil(root.size * 2))

        ShapePath {
            fillColor: root.color
            strokeColor: "transparent"
            strokeWidth: 0
            PathSvg { path: root.path }
        }
    }
}
