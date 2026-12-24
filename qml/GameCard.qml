import QtQuick
import QtQuick.Window

// One game in the grid: its cover (or a drawn one with its name), the name and playtime.
Item {
    id: root
    required property int index
    required property string gameId
    required property string gameName
    required property string gameSource
    required property string cover
    required property bool installed
    required property bool favorite
    required property bool concealed
    required property double playtime
    required property string gameState
    required property string kind
    required property double diskSize
    required property bool hasUpdate
    required property string status
    readonly property var job: Library.stores.jobs[gameId]

    property real coverWidth: 180
    property bool current: false      // has the keyboard's or controller's focus
    signal chosen()
    signal menu(real x, real y)

    readonly property bool lifted: current || ma.containsMouse
    readonly property bool active: gameState !== ""

    Item {
        id: art
        width: root.coverWidth
        height: Math.round(root.coverWidth * 1.5)
        anchors.horizontalCenter: parent.horizontalCenter
        scale: ma.pressed ? 0.98 : root.lifted ? 1.04 : 1
        opacity: root.concealed ? 0.45 : 1
        Behavior on scale { NumberAnimation { duration: Theme.medium; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springFast } }

        // Drawn cover, under the picture until there is one
        Rectangle {
            id: plain
            anchors.fill: parent
            visible: picture.status !== Image.Ready
            radius: Theme.radiusLarge
            color: Theme.surfaceHigh
            readonly property color accent: Theme.nameColor(root.gameName)
            ExpressiveShape {
                anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: parent.height * 0.17 }
                width: parent.width * 0.5
                height: width
                color: Theme.tint(plain.accent, 0.2)
                lobesA: 6 + root.gameName.length % 5
                depthA: 0.09
                Icon { anchors.centerIn: parent; path: root.kind === "soundtrack" ? Icons.music : root.kind === "tool" ? Icons.tools : Theme.sourceIcon(root.gameSource); size: parent.width * 0.5; color: plain.accent }
            }
            Text {
                anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 14; bottomMargin: 20 }
                horizontalAlignment: Text.AlignHCenter
                text: root.gameName
                color: Theme.text
                wrapMode: Text.Wrap
                maximumLineCount: 4
                elide: Text.ElideRight
                font { family: Theme.font; pixelSize: Math.max(14, root.coverWidth / 10); weight: Font.Medium }
            }
        }
        Image {
            id: picture
            anchors.fill: parent
            source: Theme.art(root.cover, Theme.radiusLarge * Screen.devicePixelRatio)
            sourceSize: Qt.size(Math.round(width * Screen.devicePixelRatio), Math.round(height * Screen.devicePixelRatio))
            opacity: status === Image.Ready ? (root.installed || root.lifted ? 1 : 0.55) : 0
            Behavior on opacity { NumberAnimation { duration: Theme.medium } }
        }

        Rectangle {
            anchors { fill: parent; margins: -4 }
            radius: Theme.radiusLarge + 4
            color: "transparent"
            border { width: 3; color: root.current ? Theme.blue : Theme.green }
            visible: root.current || root.active
        }

        // Being downloaded
        Rectangle {
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 12 }
            visible: !!root.job && root.job.action !== "uninstall"
            height: 8; radius: 4
            color: Theme.tint(Theme.bgDark, 0.82)
            Rectangle {
                x: 2; y: 2
                width: Math.max(height, (parent.width - 4) * (root.job ? root.job.progress : 0))
                height: 4; radius: 2
                color: Theme.blue
                Behavior on width { NumberAnimation { duration: Theme.medium } }
            }
        }

        // Badges: favourite, update, not installed
        Row {
            anchors { right: parent.right; top: parent.top; margins: 10 }
            spacing: 6
            Repeater {
                model: [[root.status !== "", Theme.statusIcon(root.status), Theme.statusColor(root.status)], [root.favorite, Icons.star, Theme.yellow], [root.hasUpdate, Icons.update, Theme.green], [!root.installed, Icons.download, Theme.text]]
                Rectangle {
                    required property var modelData
                    visible: modelData[0]
                    width: 28; height: 28; radius: 14
                    color: Theme.tint(Theme.bgDark, 0.82)
                    Icon { anchors.centerIn: parent; path: parent.modelData[1]; size: 16; color: parent.modelData[2] }
                }
            }
        }
    }

    Column {
        anchors { top: art.bottom; topMargin: 12; left: art.left; right: art.right }
        spacing: 1
        Text {
            width: parent.width
            text: root.gameName
            color: root.lifted ? Theme.text : Theme.textDim
            elide: Text.ElideRight
            font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium }
        }
        Text {
            width: parent.width
            text: root.job ? Theme.jobText(root.job, false)
                : root.gameState === "running" ? qsTr("Playing now")
                : root.gameState === "starting" ? qsTr("Starting…")
                : root.gameState === "stopping" ? qsTr("Stopping…")
                : root.kind === "game" || root.playtime > 0 ? Theme.duration(root.playtime)
                : root.diskSize > 0 ? Qt.locale().formattedDataSize(root.diskSize) : root.installed ? qsTr("Installed") : qsTr("Not installed")
            color: root.job ? Theme.blue : root.active ? Theme.green : Theme.textMuted
            elide: Text.ElideRight
            font { family: Theme.font; pixelSize: Theme.textSmall }
        }
    }

    MouseArea {
        id: ma
        anchors.fill: art
        hoverEnabled: Input.device === "mouse"
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        cursorShape: Qt.PointingHandCursor
        onClicked: mouse => mouse.button === Qt.RightButton ? root.menu(mouse.x, mouse.y) : root.chosen()
    }
}
