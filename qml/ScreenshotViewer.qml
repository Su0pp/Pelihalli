import QtQuick
import QtQuick.Controls.Basic as C
import QtQuick.Templates as T

// Screenshots over the whole window. Left and right go through them.
C.Popup {
    id: root
    property var shots: []
    property int index: 0
    function show(list, i) { shots = list; index = i; open() }
    signal menu(var shot, Item item)
    readonly property var shot: shots[index] ?? ({})
    // One that isn't there any more
    function drop(path) {
        const left = shots.filter(s => s.path !== path)
        if (left.length === shots.length) return
        if (!left.length) { close(); return }
        index = Math.min(index, left.length - 1)
        shots = left
    }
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
        Keys.onMenuPressed: if (root.shot.path) root.menu(root.shot, corner)
        Keys.onReturnPressed: event => { if (event.isAutoRepeat) return; if (root.shot.video) Library.captures.openFile(root.shot.path); else root.close() }
        // The small one shows until the big one has loaded
        Image { anchors { fill: parent; margins: 48 } source: root.opened || root.visible ? root.shot.thumb ?? "" : ""; fillMode: Image.PreserveAspectFit; visible: full.status !== Image.Ready }
        Image { id: full; anchors { fill: parent; margins: 48 } source: root.visible ? root.shot.full ?? "" : ""; fillMode: Image.PreserveAspectFit; asynchronous: true }
        MouseArea { anchors.fill: parent; onClicked: root.close() }
        IconButton { visible: root.shots.length > 1; navigable: false; activeFocusOnTab: false; anchors { left: parent.left; leftMargin: 16; verticalCenter: parent.verticalCenter } icon: Icons.left; size: 48; onClicked: root.step(-1) }
        IconButton { visible: root.shots.length > 1; navigable: false; activeFocusOnTab: false; anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter } icon: Icons.right; size: 48; onClicked: root.step(1) }
        IconButton {
            anchors.centerIn: parent
            visible: !!root.shot.video
            navigable: false; activeFocusOnTab: false
            icon: Icons.play; size: 72; iconSize: 36
            container: Theme.tint(Theme.bgDark, 0.7)
            onClicked: Library.captures.openFile(root.shot.path)
        }
        IconButton { id: corner; visible: !!root.shot.path; navigable: false; activeFocusOnTab: false; anchors { right: parent.right; top: parent.top; margins: 16 } icon: Icons.dots; size: 44; onClicked: root.menu(root.shot, corner) }
        Text {
            anchors { bottom: parent.bottom; bottomMargin: 16; horizontalCenter: parent.horizontalCenter }
            text: (root.shot.path ? root.shot.name + "  ·  " + new Date(root.shot.when * 1000).toLocaleString(Qt.locale(), Locale.ShortFormat) + "  ·  " : "") + qsTr("%1 of %2").arg(root.index + 1).arg(root.shots.length)
            color: Theme.textMuted
            font { family: Theme.font; pixelSize: Theme.textSmall }
        }
    }
}
