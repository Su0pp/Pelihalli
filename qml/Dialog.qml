import QtQuick
import QtQuick.Controls.Basic as C
import QtQuick.Templates as T

// The shared frame for bigger dialogs: a headline, the content, and arrow keys that move
// between whatever the content holds.
C.Popup {
    id: root
    property string title
    property real maxHeight: T.Overlay.overlay ? T.Overlay.overlay.height - 64 : 600
    default property alias content: body.data
    // What gets the focus when it opens; the first control when not set
    property Item initial: null

    parent: T.Overlay.overlay
    anchors.centerIn: parent
    width: 560
    modal: true
    focus: true
    padding: 28
    closePolicy: C.Popup.CloseOnEscape

    T.Overlay.modal: Rectangle { color: Qt.rgba(0.05, 0.05, 0.08, 0.6) }

    enter: Transition {
        NumberAnimation { property: "scale"; from: 0.92; to: 1; duration: Theme.medium; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springDefault }
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Theme.fast } }

    background: Rectangle {
        radius: Theme.radiusXL
        color: Theme.surfaceHigh
        border { width: 1; color: Theme.outline }
    }

    onOpened: if (initial) initial.forceActiveFocus(Qt.TabFocusReason); else Nav.first(contentItem)

    contentItem: Column {
        id: body
        spacing: 16
        Keys.onPressed: event => event.accepted = Nav.move(root.contentItem, event.key)
        Text {
            width: parent.width
            text: root.title
            color: Theme.text
            elide: Text.ElideRight
            font { family: Theme.font; pixelSize: Theme.textHeadline; weight: Font.Medium }
        }
    }
}
