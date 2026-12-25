import QtQuick
import QtQuick.Window

// The collections as cards, each with the covers of its best-known games fanned out.
Flickable {
    id: page
    contentHeight: cards.y + cards.height + 72
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    WheelScroll { flickable: page }

    readonly property var collections: Library.collections
    readonly property var list: collections.list
    property string currentId // the one last opened; "" is the first
    property int inSteam: 0
    signal openCollection(string id)
    signal collectionMenu(string id, Item item, real x, real y)
    signal newCollection()
    signal surprise()

    function reset() { contentY = 0; currentId = ""; look() }
    function look() { inSteam = collections.inSteam(Library.steamFolder, Library.steamAccount).filter(c => !list.some(l => l.id === "steam-" + c.key)).length }
    function toEnd() { contentY = Math.max(0, contentHeight - height) }
    // Back on the card that was opened
    function focusCurrent() {
        for (let i = 0; i < shelf.count; ++i)
            if ("status:" + shelf.itemAt(i).modelData === currentId) { shelf.itemAt(i).forceActiveFocus(Qt.TabFocusReason); return true }
        for (let i = 0; i < rep.count; ++i)
            if (rep.itemAt(i).modelData.id === currentId || currentId === "") { rep.itemAt(i).forceActiveFocus(Qt.TabFocusReason); return true }
        return false
    }
    onListChanged: if (visible) look()

    component Cover: Rectangle {
        id: cover
        property var entry
        width: 92; height: 138
        radius: Theme.radiusMedium
        color: Theme.surfaceHighest
        border { width: picture.status === Image.Ready ? 0 : 1; color: Theme.outline }
        antialiasing: true
        Text {
            anchors { fill: parent; margins: 8 }
            visible: picture.status !== Image.Ready && !!cover.entry
            text: cover.entry ? cover.entry.name : ""
            color: Theme.nameColor(text)
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.Wrap
            elide: Text.ElideRight
            font { family: Theme.font; pixelSize: Theme.textSmall; weight: Font.Medium }
        }
        Image {
            id: picture
            anchors.fill: parent
            source: cover.entry && cover.entry.cover ? Theme.art(cover.entry.cover, Theme.radiusMedium * Screen.devicePixelRatio * Theme.zoom) : ""
            sourceSize: Qt.size(Math.round(width * Screen.devicePixelRatio * Theme.zoom), Math.round(height * Screen.devicePixelRatio * Theme.zoom))
            asynchronous: true
            smooth: true
            antialiasing: true
        }
    }

    Item {
        id: header
        anchors { top: parent.top; topMargin: Theme.edge }
        width: page.width - Theme.edge
        height: 56
        Column {
            anchors { left: parent.left; verticalCenter: parent.verticalCenter; right: controls.left; rightMargin: 16 }
            spacing: 2
            Text { text: qsTr("Collections"); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textHeadline; weight: Font.Medium } }
            Text {
                width: parent.width
                text: page.list.length === 1 ? qsTr("1 collection") : qsTr("%1 collections").arg(page.list.length)
                color: Theme.textMuted
                elide: Text.ElideRight
                font { family: Theme.font; pixelSize: Theme.textSmall }
            }
        }
        Row {
            id: controls
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: 10
            Button { visible: page.inSteam > 0; icon: Icons.steam; text: page.inSteam === 1 ? qsTr("Bring in 1 from Steam") : qsTr("Bring in %1 from Steam").arg(page.inSteam); onClicked: page.collections.takeFromSteam(Library.steamFolder, Library.steamAccount) }
            Button { icon: Icons.dice; text: qsTr("Surprise me"); onClicked: page.surprise() }
            Button { kind: "filled"; icon: Icons.plus; text: qsTr("New collection"); onClicked: page.newCollection() }
        }
    }

    // The backlog: always there, and slimmer
    Row {
        id: backlog
        anchors { top: header.bottom; topMargin: Theme.edge }
        x: 6
        width: cards.width
        spacing: 12
        Repeater {
            id: shelf
            model: Theme.statuses
            Rectangle {
                id: tile
                required property string modelData
                readonly property int count: page.visible ? page.collections.summary("status:" + modelData, Library.revision).count : 0
                property bool navigable: true
                activeFocusOnTab: true
                width: (backlog.width - 3 * backlog.spacing) / 4
                height: 72
                radius: Theme.radiusLarge
                color: Theme.surface
                border { width: 1; color: tma.containsMouse ? Theme.outline : Theme.outlineDim }
                function choose() { page.currentId = "status:" + modelData; page.openCollection(page.currentId) }
                Keys.onReturnPressed: event => { if (!event.isAutoRepeat) choose() }
                Keys.onEnterPressed: choose()
                FocusRing { target: tile }
                ExpressiveShape {
                    id: badge
                    anchors { left: parent.left; leftMargin: 14; verticalCenter: parent.verticalCenter }
                    width: 44; height: 44
                    color: Theme.tint(Theme.statusColor(tile.modelData), 0.2)
                    lobesA: 8; depthA: 0.08
                    Icon { anchors.centerIn: parent; path: Theme.statusIcon(tile.modelData); size: 22; color: Theme.statusColor(tile.modelData) }
                }
                Column {
                    anchors { left: badge.right; leftMargin: 14; right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    spacing: 1
                    Text { width: parent.width; text: Theme.statusName(tile.modelData); color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                    Text { width: parent.width; text: tile.count === 1 ? qsTr("1 game") : qsTr("%1 games").arg(tile.count); color: Theme.textMuted; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textSmall } }
                }
                MouseArea { id: tma; anchors.fill: parent; hoverEnabled: Input.device === "mouse"; cursorShape: Qt.PointingHandCursor; onClicked: { tile.forceActiveFocus(); tile.choose() } }
            }
        }
    }

    Flow {
        id: cards
        anchors { top: backlog.bottom; topMargin: Theme.edge }
        x: 6 // room for the focus ring
        width: page.width - Theme.edge - 6
        spacing: 20
        readonly property int columns: Math.max(1, Math.floor((width + spacing) / (270 + spacing)))
        Repeater {
            id: rep
            model: page.list
            Rectangle {
                id: card
                required property var modelData
                readonly property var about: page.visible ? page.collections.summary(modelData.id, Library.revision) : shown
                property var shown: ({ count: 0, covers: [] })
                readonly property bool lifted: ma.containsMouse || activeFocus && Input.device !== "mouse"
                property bool navigable: true
                activeFocusOnTab: true
                width: Math.floor((cards.width - (cards.columns - 1) * cards.spacing) / cards.columns)
                height: 260
                radius: Theme.radiusXL
                color: Theme.surface
                border { width: 1; color: ma.containsMouse ? Theme.outline : Theme.outlineDim }
                function choose() { page.currentId = modelData.id; page.openCollection(modelData.id) }
                Keys.onReturnPressed: event => { if (!event.isAutoRepeat) choose() }
                Keys.onEnterPressed: choose()
                Keys.onMenuPressed: page.collectionMenu(modelData.id, card, width / 2, 60)
                FocusRing { target: card }

                Item {
                    id: fan
                    anchors { top: parent.top; topMargin: 22; horizontalCenter: parent.horizontalCenter }
                    width: 92; height: 138
                    property real spread: card.lifted ? 1.18 : 1
                    Behavior on spread { NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springDefault } }
                    Cover { visible: card.about.covers.length > 1; entry: card.about.covers[1]; x: -58 * fan.spread; y: 8; scale: 0.9; rotation: -9 * fan.spread }
                    Cover { visible: card.about.covers.length > 2; entry: card.about.covers[2]; x: 58 * fan.spread; y: 8; scale: 0.9; rotation: 9 * fan.spread }
                    Cover { visible: card.about.covers.length > 0; entry: card.about.covers[0] }
                    ExpressiveShape {
                        anchors.centerIn: parent
                        visible: card.about.covers.length === 0
                        width: 104; height: 104
                        color: Theme.tint(Theme.nameColor(card.modelData.name), 0.2)
                        lobesA: 5 + card.modelData.name.length % 5; depthA: 0.09
                        Icon { anchors.centerIn: parent; path: Icons.collections; size: 44; color: Theme.nameColor(card.modelData.name) }
                    }
                }
                Column {
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 22; bottomMargin: 20 }
                    spacing: 3
                    Text { width: parent.width; text: card.modelData.name; color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textTitle; weight: Font.Medium } }
                    Row {
                        spacing: 6
                        Text { text: card.about.count === 1 ? qsTr("1 game") : qsTr("%1 games").arg(card.about.count); color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
                        Text { visible: card.modelData.auto; text: "·"; color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
                        Icon { anchors.verticalCenter: parent.verticalCenter; visible: card.modelData.auto; path: Icons.magic; size: 14; color: Theme.purple }
                        Text { visible: card.modelData.auto; text: qsTr("fills itself"); color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
                    }
                }
                MouseArea {
                    id: ma
                    anchors.fill: parent
                    hoverEnabled: Input.device === "mouse"
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    cursorShape: Qt.PointingHandCursor
                    onClicked: mouse => { card.forceActiveFocus(); if (mouse.button === Qt.RightButton) page.collectionMenu(card.modelData.id, card, mouse.x, mouse.y); else card.choose() }
                }
            }
        }
    }

    Column {
        anchors.horizontalCenter: cards.horizontalCenter
        y: Math.max(backlog.y + backlog.height + 40, (page.height - height) / 2)
        width: Math.min(460, page.width - 80)
        spacing: 16
        visible: page.list.length === 0
        ExpressiveShape {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 112; height: 112
            lobesA: 8; depthA: 0.09
            Icon { anchors.centerIn: parent; path: Icons.collections; size: 48; color: Theme.primaryContainerText }
        }
        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: qsTr("No collections yet"); color: Theme.text; wrapMode: Text.Wrap; font { family: Theme.font; pixelSize: Theme.textHeadline } }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("Put games together by hand, or let a collection fill itself: every strategy game you own, or what you've never played.")
            color: Theme.textMuted
            wrapMode: Text.Wrap
            lineHeight: 1.2
            font { family: Theme.font; pixelSize: Theme.textBody }
        }
    }
}
