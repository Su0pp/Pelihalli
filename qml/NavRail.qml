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
        const item = itemOf(current)
        if (item) item.forceActiveFocus(Qt.TabFocusReason)
    }
    function itemOf(page) {
        for (let i = 0; i < upper.children.length; ++i)
            if (upper.children[i].entry && upper.children[i].entry.page === page) return upper.children[i]
        return null
    }
    // In a low window the pages scroll, so the one that counts comes into view
    function show(item) {
        if (!item || item.parent !== upper) return
        const edge = 16, y = item.y + upper.y, most = Math.max(0, view.contentHeight - view.height)
        if (y - edge < view.contentY) view.contentY = Math.max(0, y - edge)
        else if (y + item.height + edge > view.contentY + view.height) view.contentY = Math.min(most, y + item.height + edge - view.height)
    }
    onCurrentChanged: show(itemOf(current))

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
        onActiveFocusChanged: if (activeFocus && Input.device !== "mouse") root.show(item)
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

    Flickable {
        id: view
        anchors { top: logo.bottom; topMargin: 14; bottom: lower.top; bottomMargin: 8; left: parent.left; right: parent.right }
        contentHeight: upper.implicitHeight + 2 * upper.y
        clip: true
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        onHeightChanged: Qt.callLater(() => root.show(root.itemOf(root.current)))
        WheelScroll { flickable: view }
        Behavior on contentY { enabled: !view.moving && Input.device !== "mouse"; NumberAnimation { duration: Theme.fast } }
        Column {
            id: upper
            // The usual distance to the logo, unless that's what makes it scroll
            y: view.height >= implicitHeight + 44 ? 22 : 6
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 14
            Repeater {
                model: root.items.filter(i => !i.bottom)
                RailItem { entry: modelData }
            }
        }
    }
    // Something more above or below
    Rectangle {
        anchors { left: view.left; right: view.right; top: view.top }
        height: 24
        visible: opacity > 0
        opacity: view.contentY > 4 ? 1 : 0
        gradient: Gradient { GradientStop { position: 0; color: Theme.bg } GradientStop { position: 1; color: Qt.alpha(Theme.bg, 0) } }
        Rectangle { width: 40; height: 1; color: Theme.outline; anchors { top: parent.top; horizontalCenter: parent.horizontalCenter } }
        Behavior on opacity { NumberAnimation { duration: Theme.fast } }
    }
    Rectangle {
        anchors { left: view.left; right: view.right; bottom: view.bottom }
        height: 24
        visible: opacity > 0
        opacity: view.contentHeight - view.height - view.contentY > 4 ? 1 : 0
        gradient: Gradient { GradientStop { position: 0; color: Qt.alpha(Theme.bg, 0) } GradientStop { position: 1; color: Theme.bg } }
        Rectangle { width: 40; height: 1; color: Theme.outline; anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter } }
        Behavior on opacity { NumberAnimation { duration: Theme.fast } }
    }

    Column {
        id: lower
        anchors { bottom: parent.bottom; bottomMargin: Theme.edge; horizontalCenter: parent.horizontalCenter }
        spacing: 14
        Repeater {
            model: root.items.filter(i => i.bottom)
            RailItem { entry: modelData }
        }
    }
}
