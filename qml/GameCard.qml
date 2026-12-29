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

        // Until the picture is there
        Rectangle { anchors.fill: parent; visible: !picture.ready; radius: Theme.radiusLarge; color: Theme.surfaceHigh }
        // Drawn cover, for one that has none
        Loader {
            anchors.fill: parent
            active: root.cover === "" || picture.status === Image.Error
            sourceComponent: Component {
                DrawnCover {
                    name: root.gameName
                    sign: root.kind === "soundtrack" ? Icons.music : root.kind === "tool" ? Icons.tools : Theme.sourceIcon(root.gameSource)
                    size: Math.max(14, root.coverWidth / 10)
                }
            }
        }
        Picture {
            id: picture
            anchors.fill: parent
            path: root.cover
            corner: Theme.radiusLarge
            opacity: ready ? (root.installed || root.lifted ? 1 : 0.55) : 0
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
        Loader {
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 12 }
            active: !!root.job && root.job.action !== "uninstall"
            sourceComponent: Component {
                Rectangle {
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
            }
        }

        // Badges: favourite, update, not installed
        Row {
            anchors { right: parent.right; top: parent.top; margins: 10 }
            spacing: 6
            Repeater {
                model: [root.status, root.favorite ? "favorite" : "", root.hasUpdate ? "update" : "", root.installed ? "" : "missing"].filter(b => b !== "")
                Rectangle {
                    required property string modelData
                    width: 28; height: 28; radius: 14
                    color: Theme.tint(Theme.bgDark, 0.82)
                    Icon {
                        anchors.centerIn: parent
                        size: 16
                        path: parent.modelData === "favorite" ? Icons.star : parent.modelData === "update" ? Icons.update : parent.modelData === "missing" ? Icons.download : Theme.statusIcon(parent.modelData)
                        color: parent.modelData === "favorite" ? Theme.yellow : parent.modelData === "update" ? Theme.green : parent.modelData === "missing" ? Theme.text : Theme.statusColor(parent.modelData)
                    }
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
            // "®" or another script may come from a taller font
            lineHeightMode: Text.FixedHeight
            lineHeight: 19
            height: 19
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
