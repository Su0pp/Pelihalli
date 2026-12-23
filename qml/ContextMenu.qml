import QtQuick
import QtQuick.Controls.Basic as C
import QtQuick.Templates as T

// Right-click menu. items: [{ text, icon, action, danger, enabled }] or { separator: true }.
C.Popup {
    id: root
    property var items: []
    signal triggered(string action)

    // Opens at a point in `item`'s coordinates, kept inside the window.
    function openAt(item, x, y) {
        const p = item.mapToItem(T.Overlay.overlay, x, y)
        root.x = Math.min(p.x, T.Overlay.overlay.width - width - 8)
        root.y = Math.min(p.y, T.Overlay.overlay.height - implicitHeight - 8)
        open()
    }

    parent: T.Overlay.overlay
    width: 236
    padding: 6
    focus: true
    closePolicy: C.Popup.CloseOnEscape | C.Popup.CloseOnPressOutside

    enter: Transition {
        NumberAnimation { property: "scale"; from: 0.92; to: 1; duration: Theme.medium; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springDefault }
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 100 } }

    background: Rectangle {
        radius: Theme.radiusLarge
        color: Theme.surfaceHighest
        border.color: Theme.outline
        border.width: 1
    }

    onOpened: Nav.first(contentItem)

    contentItem: Column {
        Keys.onPressed: event => event.accepted = Nav.move(root.contentItem, event.key)
        Repeater {
            model: root.items
            Item {
                width: root.availableWidth
                height: modelData.separator ? 9 : 40
                id: row
                readonly property bool on: modelData.enabled !== false
                property bool navigable: on && !modelData.separator
                function choose() { root.close(); root.triggered(modelData.action) }
                Keys.onReturnPressed: event => { if (!event.isAutoRepeat) choose() }
                Keys.onEnterPressed: choose()
                Keys.onSpacePressed: choose()

                Rectangle {
                    visible: !!modelData.separator
                    anchors.centerIn: parent
                    width: parent.width - 16
                    height: 1
                    color: Theme.outline
                }
                Rectangle {
                    visible: !modelData.separator
                    anchors.fill: parent
                    radius: Theme.radiusMedium
                    color: modelData.danger ? Theme.red : Theme.text
                    opacity: !parent.on ? 0 : row.activeFocus && Input.device !== "mouse" ? 0.16 : ma.pressed ? 0.14 : ma.containsMouse ? 0.08 : 0
                }
                Row {
                    visible: !modelData.separator
                    anchors { left: parent.left; leftMargin: 12; verticalCenter: parent.verticalCenter }
                    spacing: 12
                    opacity: parent.on ? 1 : 0.38
                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        path: modelData.icon || ""
                        size: 18
                        color: modelData.danger ? Theme.red : Theme.textDim
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.text || ""
                        color: modelData.danger ? Theme.red : Theme.text
                        font { family: Theme.font; pixelSize: Theme.textBody }
                    }
                }
                Text {
                    visible: !modelData.separator && !!modelData.shortcut
                    anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    text: modelData.shortcut || ""
                    color: Theme.textFaint
                    font { family: Theme.font; pixelSize: Theme.textSmall }
                }
                MouseArea {
                    id: ma
                    anchors.fill: parent
                    enabled: !modelData.separator && parent.on
                    hoverEnabled: Input.device === "mouse"
                    onClicked: row.choose()
                }
            }
        }
    }
}
