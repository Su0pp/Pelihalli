import QtQuick

// Save states of a RetroArch game in the overlay: saving, going back to one, rewinding and fast-forward.
// RetroArch does these once the overlay is gone, so each closes it.
Item {
    id: root
    property string gameId
    readonly property var all: Library.states.of(gameId, Library.states.revision)
    readonly property var states_: all.states ?? []
    property int armed: -1    // the slot that was pressed once
    property int doomed: -1   // and the one to delete
    signal done()

    function start() { armed = -1; doomed = -1; scroller.contentY = 0; store.forceActiveFocus(Qt.TabFocusReason) }
    function go(what) { what(); done() }

    Flow {
        id: actions
        width: parent.width
        spacing: 10
        Button { id: store; kind: "filled"; icon: Icons.saveBackup; text: qsTr("Save here"); onClicked: root.go(() => Library.states.save(root.gameId)) }
        Repeater {
            model: root.all.rewinds ? [5, 15, 30] : []
            Button { required property int modelData; icon: Icons.rewind; text: qsTr("Back %1 s").arg(modelData); onClicked: root.go(() => Library.states.rewind(root.gameId, modelData)) }
        }
        Button { icon: Icons.fastForward; text: qsTr("Fast-forward"); onClicked: root.go(() => Library.states.fastForward(root.gameId)) }
    }
    Text {
        id: hint
        anchors { left: parent.left; right: parent.right; top: actions.bottom; topMargin: 12 }
        wrapMode: Text.Wrap
        text: root.states_.length === 0 ? qsTr("No saved states yet. They keep the game as it is at that very moment, next to its own saves.")
            : Input.device === "gamepad" ? qsTr("A goes back to a state, X deletes it. Fast-forward goes on until it's chosen again.") : qsTr("Choose a state to go back to it. Fast-forward goes on until it's chosen again.")
        color: Theme.textMuted
        font { family: Theme.font; pixelSize: 15 }
    }
    Flickable {
        id: scroller
        anchors { left: parent.left; right: parent.right; top: hint.bottom; topMargin: 12; bottom: parent.bottom }
        contentHeight: grid.height + 12
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        WheelScroll { flickable: scroller }
        Grid {
            id: grid
            x: 6; y: 6
            columns: 3
            spacing: 16
            readonly property real cell: (scroller.width - 12 - 2 * spacing) / 3
            Repeater {
                model: root.states_.length
                Item {
                    id: card
                    required property int index
                    readonly property var it: root.states_[index] ?? ({ slot: -2, saved: 0, picture: "" })
                    readonly property bool sure: root.armed === it.slot
                    readonly property bool going: root.doomed === it.slot
                    property bool navigable: true
                    activeFocusOnTab: true
                    width: grid.cell
                    height: picture.height + 32
                    function press() {
                        if (sure) root.go(() => Library.states.load(root.gameId, it.slot))
                        else { root.armed = it.slot; root.doomed = -1 }
                    }
                    function discard() {
                        if (!going) { root.doomed = it.slot; root.armed = -1; return }
                        const next = index > 0 || root.states_.length > 1
                        root.doomed = -1
                        Library.states.remove(root.gameId, it.slot)
                        if (!next) store.forceActiveFocus(Qt.TabFocusReason)
                    }
                    onActiveFocusChanged: if (!activeFocus) { if (sure) root.armed = -1; if (going) root.doomed = -1 }
                    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) press() }
                    Keys.onEnterPressed: press()
                    Keys.onSpacePressed: event => { if (!event.isAutoRepeat) press() }
                    Keys.onDeletePressed: discard()
                    Keys.onPressed: event => { if (event.key === Qt.Key_F13) { if (!event.isAutoRepeat) discard(); event.accepted = true } }
                    Rectangle {
                        id: picture
                        width: parent.width
                        height: Math.round(width * 3 / 4)
                        radius: Theme.radiusLarge
                        color: Theme.surfaceHighest
                        Icon { anchors.centerIn: parent; visible: !card.it.picture; path: Icons.saveBackup; size: 32; color: Theme.textFaint }
                        NetImage { anchors.fill: parent; visible: !!card.it.picture; source: card.it.picture }
                        Rectangle {
                            anchors.fill: parent
                            radius: parent.radius
                            visible: card.sure || card.going
                            color: Theme.tint(Theme.bgDark, 0.82)
                            Text {
                                anchors { left: parent.left; right: parent.right; margins: 14; verticalCenter: parent.verticalCenter }
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: Text.Wrap
                                text: card.going ? qsTr("Press again to delete it") : qsTr("Press again to go back. What happened since is lost.")
                                color: card.going ? Theme.red : Theme.text
                                font { family: Theme.font; pixelSize: 15; weight: Font.Medium }
                            }
                        }
                        FocusRing { target: card }
                    }
                    Text {
                        anchors { left: parent.left; leftMargin: 4; right: parent.right; top: picture.bottom; topMargin: 8 }
                        elide: Text.ElideRight
                        text: Theme.moment(card.it.saved)
                        color: Theme.textDim
                        font { family: Theme.font; pixelSize: 15 }
                    }
                    MouseArea { id: over; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { card.forceActiveFocus(Qt.MouseFocusReason); card.press() } }
                    IconButton {
                        anchors { right: picture.right; top: picture.top; margins: 6 }
                        visible: Input.device === "mouse" && (over.containsMouse || hovered)
                        navigable: false
                        icon: Icons.trash
                        tip: qsTr("Delete")
                        onClicked: { card.forceActiveFocus(Qt.MouseFocusReason); card.discard() }
                    }
                }
            }
        }
    }
}
