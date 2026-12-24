import QtQuick

// A small pill with an icon, a label and a value. With a `link` it opens that page.
Rectangle {
    id: root
    property string icon
    property color iconColor: Theme.textMuted
    property string label
    property string value
    property string link
    property string tip
    property bool navigable: link !== ""
    activeFocusOnTab: navigable
    function press() { if (link !== "") Qt.openUrlExternally(link) }
    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) press() }
    Keys.onEnterPressed: press()
    implicitWidth: row.implicitWidth + 32
    implicitHeight: 40
    radius: height / 2
    color: Theme.surfaceHigh
    FocusRing { target: root }
    Rectangle { anchors.fill: parent; radius: parent.radius; color: Theme.text; opacity: ma.pressed ? 0.12 : ma.containsMouse ? 0.06 : 0 }
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 8
        Icon { anchors.verticalCenter: parent.verticalCenter; path: root.icon; size: 18; color: root.iconColor }
        Text { anchors.verticalCenter: parent.verticalCenter; text: root.label; color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
        Text { anchors.verticalCenter: parent.verticalCenter; text: root.value; color: Theme.text; font { family: Theme.font; pixelSize: Theme.textSmall; weight: Font.DemiBold } }
    }
    MouseArea { id: ma; anchors.fill: parent; enabled: root.link !== ""; hoverEnabled: Input.device === "mouse"; cursorShape: Qt.PointingHandCursor; onClicked: root.press() }
    Tooltip { text: root.tip; shown: root.tip !== "" && (ma.containsMouse && !ma.pressed || root.activeFocus && Input.device !== "mouse") }
}
