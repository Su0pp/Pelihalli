import QtQuick

// A pill to switch on and off, or to choose one of a few. Chosen ones are filled and get
// squarer corners, like IconButton.
Rectangle {
    id: root
    property string icon
    property string text
    property string note // smaller, after the text
    property string tip: ""
    property bool checked: false
    property bool navigable: true
    signal clicked()

    activeFocusOnTab: true
    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) root.clicked() }
    Keys.onEnterPressed: root.clicked()
    Keys.onSpacePressed: event => { if (!event.isAutoRepeat) root.clicked() }

    implicitWidth: row.implicitWidth + 28
    implicitHeight: 40
    radius: checked ? Theme.radiusMedium : height / 2
    color: checked ? Theme.primaryContainer : Theme.surfaceHighest
    Behavior on radius { NumberAnimation { duration: Theme.medium; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springFast } }
    Behavior on color { ColorAnimation { duration: Theme.fast } }
    FocusRing { target: root }

    Rectangle {
        anchors.fill: parent
        radius: parent.radius
        color: Theme.text
        opacity: ma.pressed ? 0.14 : ma.containsMouse ? 0.08 : 0
    }
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 8
        Icon { anchors.verticalCenter: parent.verticalCenter; visible: root.icon !== ""; path: root.icon; size: 18; color: root.checked ? Theme.primaryContainerText : Theme.textMuted }
        Text { anchors.verticalCenter: parent.verticalCenter; text: root.text; color: root.checked ? Theme.primaryContainerText : Theme.textDim; font { family: Theme.font; pixelSize: Theme.textSmall; weight: Font.Medium } }
        Text { anchors.verticalCenter: parent.verticalCenter; visible: text !== ""; text: root.note; color: root.checked ? Theme.primaryContainerText : Theme.textMuted; opacity: root.checked ? 0.75 : 1; font { family: Theme.font; pixelSize: Theme.textSmall } }
    }
    MouseArea { id: ma; anchors.fill: parent; hoverEnabled: Input.device === "mouse"; cursorShape: Qt.PointingHandCursor; onClicked: root.clicked() }
    Tooltip { text: root.tip; shown: root.tip !== "" && (ma.containsMouse && !ma.pressed || root.activeFocus && Input.device !== "mouse") }
}
