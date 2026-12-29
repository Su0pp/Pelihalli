import QtQuick
import QtQuick.Window

// A cover on one of couch mode's shelves.
Item {
    id: root
    required property int index
    required property string gameId
    required property string gameName
    required property string gameSource
    required property string cover
    required property bool installed
    required property bool favorite
    required property string gameState
    readonly property var job: Library.stores.jobs[gameId]
    property bool current: false // in front, with the focus on its shelf
    readonly property bool active: gameState !== ""
    signal chosen()
    signal menu()

    z: current ? 1 : 0

    Item {
        id: art
        anchors.fill: parent
        scale: ma.pressed ? 1.02 : root.current ? 1.07 : 1
        Behavior on scale { NumberAnimation { duration: Theme.medium; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springFast } }
        Rectangle { anchors.fill: parent; visible: !picture.ready; radius: Theme.radiusLarge; color: Theme.surfaceHigh }
        Loader {
            anchors.fill: parent
            active: root.cover === "" || picture.status === Image.Error
            sourceComponent: Component { DrawnCover { name: root.gameName; sign: Theme.sourceIcon(root.gameSource); lines: 3 } }
        }
        Picture {
            id: picture
            // Sharp when it's lifted, too
            dots: Screen.devicePixelRatio * Theme.couchZoom * 1.07
            anchors.fill: parent
            path: root.cover
            corner: Theme.radiusLarge
            opacity: ready ? (root.installed || root.current ? 1 : 0.55) : 0
            Behavior on opacity { NumberAnimation { duration: Theme.medium } }
        }
        Rectangle {
            anchors { fill: parent; margins: -4 }
            radius: Theme.radiusLarge + 4
            color: "transparent"
            border { width: 3; color: root.current ? Theme.blue : Theme.green }
            visible: root.current || root.active
        }
        Loader {
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 10 }
            active: !!root.job && root.job.action !== "uninstall"
            sourceComponent: Component {
                Rectangle {
                    height: 8; radius: 4
                    color: Theme.tint(Theme.bgDark, 0.82)
                    Rectangle { x: 2; y: 2; width: Math.max(height, (parent.width - 4) * (root.job?.progress ?? 0)); height: 4; radius: 2; color: Theme.blue }
                }
            }
        }
        Row {
            anchors { right: parent.right; top: parent.top; margins: 8 }
            spacing: 5
            Repeater {
                model: [root.favorite ? "favorite" : "", root.installed ? "" : "missing"].filter(b => b !== "")
                Rectangle {
                    required property string modelData
                    width: 26; height: 26; radius: 13
                    color: Theme.tint(Theme.bgDark, 0.82)
                    Icon { anchors.centerIn: parent; path: parent.modelData === "favorite" ? Icons.star : Icons.download; size: 15; color: parent.modelData === "favorite" ? Theme.yellow : Theme.text }
                }
            }
        }
    }
    MouseArea {
        id: ma
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        cursorShape: Qt.PointingHandCursor
        onClicked: mouse => mouse.button === Qt.RightButton ? root.menu() : root.chosen()
    }
}
