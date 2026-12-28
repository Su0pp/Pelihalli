import QtQuick

// The user's own screenshots and recordings, of all games or one.
FocusScope {
    id: page
    property string game: "" // "" for all
    readonly property var captures: Library.captures
    readonly property var games: captures.games(captures.revision + Library.revision)
    readonly property var shots: captures.of(game, captures.revision + Library.revision)
    property FilePicker picker
    signal show(var list, int index)
    signal openGame(string id)
    signal shotMenu(var shot, Item item)
    onGamesChanged: if (game !== "" && !games.some(g => g.id === game)) game = ""
    onGameChanged: { grid.currentIndex = 0; grid.positionViewAtBeginning() }

    function look() { captures.look() }
    function reset() { if (!captures.revision) captures.look(); grid.positionViewAtIndex(grid.currentIndex, GridView.Contain) }
    function toEnd() {}
    function refocus() { if (grid.count) grid.forceActiveFocus(); else Nav.first(page); return true }
    function choose(i) { if (shots[i].video) captures.openFile(shots[i].path); else show(shots, i) }

    Column {
        id: header
        anchors { left: parent.left; leftMargin: 12; top: parent.top; topMargin: Theme.edge; right: tools.left; rightMargin: 16 }
        spacing: 2
        Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Screenshots"); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textHeadline; weight: Font.Medium } }
        Text { text: page.captures.looking && !grid.count ? qsTr("Looking…") : grid.count === 1 ? qsTr("1 picture or clip") : qsTr("%1 pictures and clips").arg(grid.count); color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
    }
    Row {
        id: tools
        anchors { right: parent.right; rightMargin: Theme.edge; verticalCenter: header.verticalCenter }
        spacing: 8
        Picker {
            visible: page.games.length > 0
            options: [{ label: qsTr("All games"), value: "" }].concat(page.games.map(g => ({ label: g.name + "  ·  " + g.count, value: g.id })))
            current: page.game
            onPicked: v => page.game = v
        }
        IconButton { icon: Icons.refresh; onClicked: page.look() }
    }
    GridView {
        id: grid
        property bool navigable: count > 0
        property Item navItem: currentItem
        readonly property int columns: Math.max(1, Math.round((width - 16) / 330))
        anchors { left: parent.left; leftMargin: 4; right: parent.right; rightMargin: Theme.edge - 8; top: header.bottom; topMargin: 12; bottom: parent.bottom }
        clip: true
        focus: true
        cellWidth: Math.floor(width / columns)
        cellHeight: Math.round((cellWidth - 16) * 9 / 16) + 58
        topMargin: 8
        bottomMargin: 70
        boundsBehavior: Flickable.StopAtBounds
        highlightMoveDuration: 160
        cacheBuffer: 400
        model: page.shots.length // a number, so what has the focus stays
        WheelScroll { flickable: grid }
        Keys.onPressed: event => {
            event.accepted = true
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) { if (!event.isAutoRepeat) page.choose(currentIndex) }
            else if (event.key === Qt.Key_Menu && currentItem) page.shotMenu(page.shots[currentIndex], currentItem)
            else if (event.key === Qt.Key_PageDown) currentIndex = Math.min(count - 1, currentIndex + 3 * columns)
            else if (event.key === Qt.Key_PageUp) currentIndex = Math.max(0, currentIndex - 3 * columns)
            else if (event.key === Qt.Key_Home) currentIndex = 0
            else if (event.key === Qt.Key_End) currentIndex = count - 1
            else if (event.key === Qt.Key_Down && currentIndex + columns >= count && Math.floor(currentIndex / columns) < Math.floor((count - 1) / columns)) currentIndex = count - 1
            else event.accepted = false
        }
        delegate: Item {
            id: cell
            required property int index
            readonly property var shot: page.shots[index] ?? ({})
            readonly property bool chosen: GridView.isCurrentItem && grid.activeFocus
            width: grid.cellWidth
            height: grid.cellHeight
            NetImage {
                id: picture
                x: 8
                width: parent.width - 16
                height: Math.round(width * 9 / 16)
                source: cell.shot.thumb ?? ""
                scale: cell.chosen && Input.device !== "mouse" ? 1.03 : 1
                Behavior on scale { NumberAnimation { duration: Theme.medium; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springFast } }
                Rectangle { anchors { fill: parent; margins: -4 } radius: Theme.radiusLarge + 4; color: "transparent"; border { width: 2; color: Theme.blue } visible: cell.chosen && Input.device !== "mouse" }
                Rectangle {
                    anchors.centerIn: parent
                    width: 52; height: 52; radius: 26
                    color: Theme.tint(Theme.bgDark, 0.75)
                    visible: !!cell.shot.video
                    Icon { anchors.centerIn: parent; path: Icons.play; size: 26; color: Theme.text }
                }
            }
            Text { anchors { left: picture.left; leftMargin: 4; right: picture.right; top: picture.bottom; topMargin: 8 } text: cell.shot.name ?? ""; color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
            Text { anchors { left: picture.left; leftMargin: 4; right: picture.right; top: picture.bottom; topMargin: 27 } text: cell.shot.when ? new Date(cell.shot.when * 1000).toLocaleString(Qt.locale(), Locale.ShortFormat) : ""; color: Theme.textMuted; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textSmall } }
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                cursorShape: Qt.PointingHandCursor
                onClicked: event => {
                    grid.currentIndex = cell.index
                    grid.forceActiveFocus()
                    if (event.button === Qt.RightButton) page.shotMenu(cell.shot, cell)
                    else page.choose(cell.index)
                }
            }
        }
    }
    Column {
        anchors.centerIn: parent
        width: Math.min(parent.width - 80, 560)
        spacing: 14
        visible: grid.count === 0 && !page.captures.looking
        Icon { anchors.horizontalCenter: parent.horizontalCenter; path: Icons.pictures; size: 40; color: Theme.textFaint }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("Screenshots and recordings you make while playing show up here, sorted by game. Steam's do too. Settings has the folders that are looked into, and a button to take them with.")
            color: Theme.textMuted
            wrapMode: Text.Wrap
            lineHeight: 1.3
            font { family: Theme.font; pixelSize: Theme.textBody }
        }
    }
}
