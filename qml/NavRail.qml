import QtQuick

// M3 Expressive navigation rail: the chosen page's icon sits in a pill that
// springs open sideways; hovering the others shows a soft state layer.
FocusScope {
    id: root
    property int current: 0
    // [{ icon, label, page, bottom }]; `current` and `picked` use the page index
    property var items: []
    // Shown as a number on the downloads page. Apart from `items`, so they aren't made anew with it
    property int downloads: 0
    signal picked(int index)
    function focusCurrent() {
        for (let i = 0; i < upper.children.length; ++i) {
            const item = upper.children[i]
            if (item.entry && item.entry.page === current) item.forceActiveFocus(Qt.TabFocusReason)
        }
    }

    width: 92

    ExpressiveShape {
        id: logo
        anchors { top: parent.top; topMargin: Theme.edge + 2; horizontalCenter: parent.horizontalCenter }
        width: 52; height: 52
        color: Theme.primaryContainer
        lobesA: 12; depthA: 0.06
        Icon { anchors.centerIn: parent; path: Icons.controller; size: 26; color: Theme.primaryContainerText }
    }

    component RailItem: Item {
        id: item
        property var entry
        readonly property bool chosen: entry.page === root.current
        width: 80
        height: 56
        property bool navigable: true
        activeFocusOnTab: true
        Keys.onReturnPressed: root.picked(entry.page)
        Keys.onEnterPressed: root.picked(entry.page)
        Keys.onSpacePressed: root.picked(entry.page)


        Rectangle {
            id: pill
            anchors { top: parent.top; horizontalCenter: parent.horizontalCenter }
            height: 32
            width: item.chosen || ma.containsMouse || item.activeFocus ? 56 : 32
            radius: height / 2
            color: item.chosen ? Theme.primaryContainer : item.activeFocus && Input.device !== "mouse" ? Theme.surfaceHighest : Theme.text
            opacity: item.chosen ? 1 : item.activeFocus && Input.device !== "mouse" ? 0.999 : ma.pressed ? 0.12 : ma.containsMouse ? 0.07 : 0
            FocusRing { target: item }
            Behavior on width { NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springFast } }
            Behavior on opacity { NumberAnimation { duration: Theme.fast } }
        }
        Icon {
            anchors.centerIn: pill
            path: item.entry.icon
            size: 22
            color: item.chosen ? Theme.primaryContainerText : Theme.textDim
        }
        Rectangle {
            anchors { left: pill.horizontalCenter; leftMargin: 6; top: parent.top; topMargin: -2 }
            visible: item.entry.icon === Icons.downloads && root.downloads > 0
            width: Math.max(height, count.implicitWidth + 10)
            height: 18; radius: 9
            color: Theme.blue
            Text { id: count; anchors.centerIn: parent; text: root.downloads; color: Theme.bgDark; font { family: Theme.font; pixelSize: 11; weight: Font.Bold } }
        }
        Text {
            anchors { top: pill.bottom; topMargin: 4; horizontalCenter: parent.horizontalCenter }
            text: item.entry.label
            color: item.chosen ? Theme.text : Theme.textMuted
            font { family: Theme.font; pixelSize: Theme.textSmall; weight: item.chosen ? Font.DemiBold : Font.Medium }
        }
        MouseArea {
            id: ma
            anchors.fill: parent
            hoverEnabled: Input.device === "mouse"
            cursorShape: Qt.PointingHandCursor
            onClicked: root.picked(item.entry.page)
        }
    }

    Column {
        id: upper
        anchors { top: logo.bottom; topMargin: 36; horizontalCenter: parent.horizontalCenter }
        spacing: 14
        Repeater {
            model: root.items.filter(i => !i.bottom)
            RailItem { entry: modelData }
        }
    }

    Column {
        anchors { bottom: parent.bottom; bottomMargin: Theme.edge; horizontalCenter: parent.horizontalCenter }
        spacing: 14
        Repeater {
            model: root.items.filter(i => i.bottom)
            RailItem { entry: modelData }
        }
    }
}
