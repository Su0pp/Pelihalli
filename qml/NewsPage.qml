import QtQuick

// What the makers of the user's games have posted lately.
FocusScope {
    id: page
    property string show: "all" // "patch" or "fresh"
    readonly property var news: Library.news
    readonly property var all: { if (!visible) return []; return news.feed(news.revision + Library.revision) }
    readonly property var posts: show === "all" ? all : all.filter(p => show === "patch" ? p.patch : p.fresh)
    signal openPost(string id, string key)
    signal openGame(string id)
    onShowChanged: { list.currentIndex = 0; list.positionViewAtBeginning() }

    function reset() { news.look() }
    function toEnd() {}
    function refocus() { if (list.count) { list.forceActiveFocus(); list.positionViewAtIndex(list.currentIndex, ListView.Contain) } else Nav.first(page); return true }
    Component.onCompleted: news.look()

    Column {
        id: header
        anchors { left: parent.left; leftMargin: 12; top: parent.top; topMargin: Theme.edge; right: tools.left; rightMargin: 16 }
        spacing: 2
        Text { width: parent.width; elide: Text.ElideRight; text: qsTr("News"); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textHeadline; weight: Font.Medium } }
        Text {
            width: parent.width
            elide: Text.ElideRight
            text: !Settings.online ? qsTr("Looking things up online is off in Settings")
                : page.news.looking ? qsTr("Looking…") : qsTr("From games you have installed, starred or played lately")
            color: Theme.textMuted
            font { family: Theme.font; pixelSize: Theme.textSmall }
        }
    }
    Row {
        id: tools
        anchors { right: parent.right; rightMargin: Theme.edge; verticalCenter: header.verticalCenter }
        spacing: 8
        Segmented {
            options: [{ label: qsTr("Everything"), value: "all" }, { label: qsTr("Patch notes"), value: "patch" }, { label: qsTr("Since I last played"), value: "fresh" }]
            current: page.show
            onPicked: v => page.show = v
        }
        IconButton { icon: Icons.refresh; tip: qsTr("Look again"); opacity: page.news.looking ? 0.5 : 1; onClicked: if (!page.news.looking) page.news.look(true) }
    }
    ListView {
        id: list
        property bool navigable: count > 0
        property Item navItem: currentItem
        anchors { left: parent.left; leftMargin: 12; right: parent.right; rightMargin: Theme.edge; top: header.bottom; topMargin: 14; bottom: parent.bottom }
        clip: true
        spacing: 4
        topMargin: 8
        bottomMargin: 70
        boundsBehavior: Flickable.StopAtBounds
        highlightMoveDuration: 160
        model: page.posts.length // a number, so what has the focus stays
        WheelScroll { flickable: list }
        function open(i) { const p = page.posts[i]; if (p) page.openPost(p.id, p.key) }
        Keys.onPressed: event => {
            event.accepted = true
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) { if (!event.isAutoRepeat) open(currentIndex) }
            else if (event.key === Qt.Key_Menu) { const p = page.posts[currentIndex]; if (p) page.openGame(p.id) }
            else if (event.key === Qt.Key_PageDown) currentIndex = Math.min(count - 1, currentIndex + 6)
            else if (event.key === Qt.Key_PageUp) currentIndex = Math.max(0, currentIndex - 6)
            else if (event.key === Qt.Key_Home) currentIndex = 0
            else if (event.key === Qt.Key_End) currentIndex = count - 1
            else event.accepted = false
        }
        delegate: Rectangle {
            id: row
            required property int index
            readonly property var post: page.posts[index] ?? ({ title: "" })
            property bool broken: false // its picture can't be had
            onPostChanged: broken = false
            readonly property bool current: ListView.isCurrentItem && list.activeFocus && Input.device !== "mouse"
            width: ListView.view.width
            height: 100
            radius: Theme.radiusLarge
            color: current ? Theme.primaryContainer : area.containsMouse ? Theme.surfaceHigh : Theme.surface
            NetImage { id: thumb; x: 10; anchors.verticalCenter: parent.verticalCenter; width: 142; height: 80; sourceWidth: 480; radius: Theme.radiusMedium; source: row.post.picture && !row.broken ? row.post.picture : Theme.file(row.post.hero); onFailed: if (row.post.picture) row.broken = true }
            Column {
                anchors { left: thumb.right; leftMargin: 16; right: side.left; rightMargin: 16; verticalCenter: parent.verticalCenter }
                spacing: 3
                Row {
                    spacing: 8
                    Rectangle { anchors.verticalCenter: parent.verticalCenter; visible: !!row.post.fresh; width: 8; height: 8; radius: 4; color: Theme.blue }
                    Text { text: row.post.game ?? ""; textFormat: Text.PlainText; color: row.current ? Theme.primaryContainerText : Theme.blue; font { family: Theme.font; pixelSize: Theme.textSmall; weight: Font.Medium } }
                }
                Text { width: parent.width; elide: Text.ElideRight; text: row.post.title; textFormat: Text.PlainText; color: Theme.text; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                Text { width: parent.width; elide: Text.ElideRight; maximumLineCount: 1; text: row.post.about ?? ""; textFormat: Text.PlainText; color: row.current ? Theme.textDim : Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
            }
            Column {
                id: side
                anchors { right: parent.right; rightMargin: 20; verticalCenter: parent.verticalCenter }
                width: 110
                spacing: 8
                Text { anchors.right: parent.right; text: Theme.when(row.post.date ?? 0); color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
                PatchTag { anchors.right: parent.right; visible: !!row.post.patch }
            }
            MouseArea {
                id: area
                anchors.fill: parent
                hoverEnabled: Input.device === "mouse"
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                cursorShape: Qt.PointingHandCursor
                onClicked: event => { list.currentIndex = row.index; list.forceActiveFocus(); if (event.button === Qt.RightButton) page.openGame(row.post.id); else list.open(row.index) }
            }
        }
    }
    Text {
        anchors.centerIn: list
        visible: list.count === 0 && !page.news.looking
        width: Math.min(560, list.width - 48)
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        text: page.show === "fresh" ? qsTr("Nothing new since you last played") : page.show === "patch" ? qsTr("No patch notes") : qsTr("No news yet. It comes from Steam, for games that are sold there, wherever your copy is from.")
        color: Theme.textMuted
        font { family: Theme.font; pixelSize: Theme.textBody }
    }
}
