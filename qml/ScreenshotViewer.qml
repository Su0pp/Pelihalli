import QtQuick
import QtQuick.Controls.Basic as C
import QtQuick.Templates as T

// Screenshots over the whole window. Left and right go through them.
C.Popup {
    id: root
    property var shots: []
    property int index: 0
    function show(list, i) { shots = list; index = i; open() }
    function step(d) { index = (index + d + shots.length) % shots.length }

    parent: T.Overlay.overlay
    width: parent ? parent.width : 0
    height: parent ? parent.height : 0
    modal: true
    focus: true
    padding: 0
    background: Rectangle { color: Qt.rgba(0.04, 0.04, 0.06, 0.94) }
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.medium } }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Theme.fast } }

    contentItem: Item {
        focus: true
        Keys.onLeftPressed: root.step(-1)
        Keys.onRightPressed: root.step(1)
        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) root.close() }
        // The small one shows until the big one has loaded
        Image { anchors { fill: parent; margins: 48 } source: root.shots[root.index]?.thumb ?? ""; fillMode: Image.PreserveAspectFit; visible: full.status !== Image.Ready }
        Image { id: full; anchors { fill: parent; margins: 48 } source: root.shots[root.index]?.full ?? ""; fillMode: Image.PreserveAspectFit; asynchronous: true }
        MouseArea { anchors.fill: parent; onClicked: root.close() }
        IconButton { visible: root.shots.length > 1; navigable: false; activeFocusOnTab: false; anchors { left: parent.left; leftMargin: 16; verticalCenter: parent.verticalCenter } icon: Icons.left; size: 48; onClicked: root.step(-1) }
        IconButton { visible: root.shots.length > 1; navigable: false; activeFocusOnTab: false; anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter } icon: Icons.right; size: 48; onClicked: root.step(1) }
        Text {
            anchors { bottom: parent.bottom; bottomMargin: 16; horizontalCenter: parent.horizontalCenter }
            text: qsTr("%1 of %2").arg(root.index + 1).arg(root.shots.length)
            color: Theme.textMuted
            font { family: Theme.font; pixelSize: Theme.textSmall }
        }
    }
}
