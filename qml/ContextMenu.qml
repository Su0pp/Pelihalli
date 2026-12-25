import QtQuick
import QtQuick.Controls.Basic as C
import QtQuick.Templates as T

// A menu. items: [{ text, icon, action, danger, enabled }], { separator: true } or { header: text }.
// It scrolls when it's taller than the window.
C.Popup {
    id: root
    property var items: []
    signal triggered(string action)

    // Added up here instead of read from the column, which is only laid out a moment after
    // the items change; openAt() needs it before that.
    readonly property real fullHeight: items.reduce((sum, i) => sum + heightOf(i), 0)
    function heightOf(item) { return item.separator ? 9 : item.header ? 34 : 40 }

    // Opens at a point in `item`'s coordinates, kept inside the window.
    function openAt(item, x, y) {
        const p = item.mapToItem(T.Overlay.overlay, x, y)
        root.x = Math.min(p.x, T.Overlay.overlay.width - width * Theme.zoom - 8)
        root.y = Math.max(8, Math.min(p.y, T.Overlay.overlay.height - implicitHeight * Theme.zoom - 8))
        open()
    }

    parent: T.Overlay.overlay
    scale: Theme.zoom
    transformOrigin: C.Popup.TopLeft
    width: 236
    padding: 6
    focus: true
    closePolicy: C.Popup.CloseOnEscape | C.Popup.CloseOnPressOutside

    enter: Transition {
        NumberAnimation { property: "scale"; from: 0.92 * Theme.zoom; to: Theme.zoom; duration: Theme.medium; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springDefault }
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

    contentItem: Flickable {
        id: scroller
        implicitHeight: Math.min(root.fullHeight, (root.parent ? root.parent.height : 600) / Theme.zoom - 40)
        contentHeight: root.fullHeight
        clip: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        Keys.onPressed: event => event.accepted = Nav.move(root.contentItem, event.key)
        WheelScroll { flickable: scroller }
        Column {
        id: column
        width: scroller.width
        Repeater {
            model: root.items
            Item {
                width: root.availableWidth
                height: root.heightOf(modelData)
                id: row
                readonly property bool on: modelData.enabled !== false
                readonly property bool plain: !modelData.separator && !modelData.header
                property bool navigable: on && plain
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
                Text {
                    visible: !!modelData.header
                    anchors { left: parent.left; leftMargin: 12; bottom: parent.bottom; bottomMargin: 6 }
                    text: modelData.header || ""
                    color: Theme.textMuted
                    font { family: Theme.font; pixelSize: Theme.textSmall; weight: Font.Medium }
                }
                Rectangle {
                    visible: row.plain
                    anchors.fill: parent
                    radius: Theme.radiusMedium
                    color: modelData.danger ? Theme.red : Theme.text
                    opacity: !parent.on ? 0 : row.activeFocus && Input.device !== "mouse" ? 0.16 : ma.pressed ? 0.14 : ma.containsMouse ? 0.08 : 0
                }
                Row {
                    visible: row.plain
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
                        width: Math.min(implicitWidth, row.width - 54)
                        elide: Text.ElideMiddle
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
                    enabled: row.plain && parent.on
                    hoverEnabled: Input.device === "mouse"
                    onClicked: row.choose()
                }
            }
        }
    }
    }
}
