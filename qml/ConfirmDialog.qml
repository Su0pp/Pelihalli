import QtQuick
import QtQuick.Controls.Basic as C
import QtQuick.Templates as T

// M3 dialog: icon in a cookie shape, headline, text, and two buttons.
C.Popup {
    id: root
    property string icon: Icons.warning
    property color accent: Theme.red
    property string title
    property string body
    property string confirmText: qsTr("OK")
    property string confirmIcon: ""
    property var onConfirm: null

    function ask(t, b, confirm, fn) {
        title = t; body = b; confirmText = confirm; onConfirm = fn
        open()
    }

    parent: T.Overlay.overlay
    // By hand: centerIn counts the scale in the position, and then it's scaled around the middle
    x: parent ? Math.round((parent.width - width) / 2) : 0
    y: parent ? Math.round((parent.height - height) / 2) : 0
    scale: Theme.zoom
    width: 380
    modal: true
    focus: true
    padding: 24
    closePolicy: C.Popup.CloseOnEscape | C.Popup.CloseOnPressOutside

    onOpened: confirm.forceActiveFocus(Qt.TabFocusReason)

    T.Overlay.modal: Rectangle { color: Qt.rgba(0.05, 0.05, 0.08, 0.6) }

    enter: Transition {
        NumberAnimation { property: "scale"; from: 0.9 * Theme.zoom; to: Theme.zoom; duration: Theme.medium; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springDefault }
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; to: 0; duration: Theme.fast }
    }

    background: Rectangle {
        radius: Theme.radiusXL
        color: Theme.surfaceHigh
        border.color: Theme.outline
        border.width: 1
    }

    contentItem: Column {
        spacing: 16
        Keys.onPressed: event => event.accepted = Nav.move(root.contentItem, event.key)
        ExpressiveShape {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 56; height: 56
            color: Theme.tint(root.accent, 0.18)
            lobesA: 8; depthA: 0.08
            Icon { anchors.centerIn: parent; path: root.icon; size: 26; color: root.accent }
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: root.title
            color: Theme.text
            font { family: Theme.font; pixelSize: Theme.textHeadline - 2 }
        }
        Text {
            width: parent.width
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            text: root.body
            color: Theme.textDim
            font { family: Theme.font; pixelSize: Theme.textBody }
            lineHeight: 1.2
        }
        Item { width: 1; height: 4 }
        Row {
            anchors.right: parent.right
            spacing: 8
            Button { kind: "text"; text: qsTr("Cancel"); onClicked: root.close() }
            Button {
                id: confirm
                kind: "danger"
                accent: root.accent
                text: root.confirmText
                onClicked: {
                    const fn = root.onConfirm
                    root.close()
                    if (fn) fn()
                }
            }
        }
    }
}
