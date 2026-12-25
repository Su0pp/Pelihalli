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
        Rectangle {
            id: plain
            anchors.fill: parent
            visible: picture.status !== Image.Ready
            radius: Theme.radiusLarge
            color: Theme.surfaceHigh
            readonly property color accent: Theme.nameColor(root.gameName)
            ExpressiveShape {
                anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: parent.height * 0.17 }
                width: parent.width * 0.5; height: width
                color: Theme.tint(plain.accent, 0.2)
                lobesA: 6 + root.gameName.length % 5; depthA: 0.09
                Icon { anchors.centerIn: parent; path: Theme.sourceIcon(root.gameSource); size: parent.width * 0.5; color: plain.accent }
            }
            Text {
                anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 12; bottomMargin: 18 }
                horizontalAlignment: Text.AlignHCenter
                text: root.gameName
                color: Theme.text
                wrapMode: Text.Wrap
                maximumLineCount: 3
                elide: Text.ElideRight
                font { family: Theme.font; pixelSize: 16; weight: Font.Medium }
            }
        }
        Image {
            id: picture
            // Sharp when it's lifted, too
            readonly property real dots: Screen.devicePixelRatio * Theme.zoom * 1.07
            anchors.fill: parent
            source: Theme.art(root.cover, Theme.radiusLarge * dots)
            sourceSize: Qt.size(Math.round(root.width * dots), Math.round(root.height * dots))
            opacity: status === Image.Ready ? (root.installed || root.current ? 1 : 0.55) : 0
            Behavior on opacity { NumberAnimation { duration: Theme.medium } }
        }
        Rectangle {
            anchors { fill: parent; margins: -4 }
            radius: Theme.radiusLarge + 4
            color: "transparent"
            border { width: 3; color: root.current ? Theme.blue : Theme.green }
            visible: root.current || root.active
        }
        Rectangle {
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 10 }
            visible: !!root.job && root.job.action !== "uninstall"
            height: 8; radius: 4
            color: Theme.tint(Theme.bgDark, 0.82)
            Rectangle { x: 2; y: 2; width: Math.max(height, (parent.width - 4) * (root.job?.progress ?? 0)); height: 4; radius: 2; color: Theme.blue }
        }
        Row {
            anchors { right: parent.right; top: parent.top; margins: 8 }
            spacing: 5
            Repeater {
                model: [[root.favorite, Icons.star, Theme.yellow], [!root.installed, Icons.download, Theme.text]]
                Rectangle {
                    required property var modelData
                    visible: modelData[0]
                    width: 26; height: 26; radius: 13
                    color: Theme.tint(Theme.bgDark, 0.82)
                    Icon { anchors.centerIn: parent; path: parent.modelData[1]; size: 15; color: parent.modelData[2] }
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
