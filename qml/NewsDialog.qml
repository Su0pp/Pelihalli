import QtQuick

// A game's posts, with the chosen one to read.
Dialog {
    id: root
    property string gameId
    property string key
    readonly property var all: gameId === "" ? [] : Library.news.of(gameId, Library.news.revision)
    readonly property int at: Math.max(0, all.findIndex(p => p.key === key))
    readonly property var post: all[at] ?? ({ title: "" })
    readonly property var article: gameId === "" || !post.key ? [] : Library.news.article(gameId, post.key)
    width: Math.min(1040, maxWidth)
    title: gameId === "" ? "" : qsTr("News about %1").arg(Library.get(gameId, Library.revision).name ?? "")
    initial: scroller
    function show(id, which) {
        gameId = id; key = which ?? ""; scroller.contentY = 0
        open()
        list.contentY = Math.max(0, Math.min(at * 72 - 72, list.contentHeight - list.height))
        Library.news.open(id)
    }

    Item {
        width: parent.width
        height: Math.min(640, root.maxHeight - 170)
        Flickable {
            id: list
            width: 264
            height: parent.height
            contentHeight: rows.implicitHeight + 8
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            WheelScroll { flickable: list }
            Column {
                id: rows
                x: 4; y: 4
                width: parent.width - 12
                spacing: 4
                Repeater {
                    model: root.all.length
                    Rectangle {
                        id: row
                        required property int index
                        readonly property var it: root.all[index] ?? ({ title: "" })
                        readonly property bool chosen: index === root.at
                        property bool navigable: true
                        activeFocusOnTab: true
                        function pick() { root.key = it.key; scroller.contentY = 0 }
                        width: rows.width
                        height: 68
                        radius: Theme.radiusLarge
                        color: chosen ? Theme.primaryContainer : over.containsMouse ? Theme.surfaceHighest : "transparent"
                        FocusRing { target: row }
                        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) pick() }
                        Keys.onEnterPressed: pick()
                        Keys.onSpacePressed: event => { if (!event.isAutoRepeat) pick() }
                        Column {
                            anchors { left: parent.left; leftMargin: 14; right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                            spacing: 1
                            Text { width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; text: row.it.title; color: row.chosen ? Theme.primaryContainerText : Theme.text; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                            Row {
                                spacing: 8
                                Rectangle { anchors.verticalCenter: parent.verticalCenter; visible: !!row.it.fresh; width: 8; height: 8; radius: 4; color: Theme.blue }
                                Text { text: Theme.when(row.it.date ?? 0) + (row.it.patch ? "  ·  " + qsTr("Patch notes") : ""); color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
                            }
                        }
                        MouseArea { id: over; anchors.fill: parent; hoverEnabled: Input.device === "mouse"; cursorShape: Qt.PointingHandCursor; onClicked: row.pick() }
                    }
                }
            }
        }
        Flickable {
            id: scroller
            // Up and down read on, until there's no more
            property bool navigable: true
            readonly property real end: Math.max(0, contentHeight - height)
            activeFocusOnTab: true
            anchors { left: list.right; leftMargin: 20; right: parent.right; top: parent.top; bottom: parent.bottom }
            contentHeight: page.implicitHeight + 32
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            function by(much) { glide.to = Math.max(0, Math.min(end, (glide.running ? glide.to : contentY) + much)); glide.restart() }
            NumberAnimation { id: glide; target: scroller; property: "contentY"; duration: Theme.fast; easing.type: Easing.OutCubic }
            onMovementStarted: glide.stop()
            WheelScroll { flickable: scroller }
            Keys.onPressed: event => {
                event.accepted = true
                const place = glide.running ? glide.to : contentY
                if (event.key === Qt.Key_Down && place < end - 1) by(110)
                else if (event.key === Qt.Key_Up && place > 1) by(-110)
                else if (event.key === Qt.Key_PageDown || event.key === Qt.Key_Space) by(height * 0.85)
                else if (event.key === Qt.Key_PageUp) by(-height * 0.85)
                else if (event.key === Qt.Key_Home) by(-contentHeight)
                else if (event.key === Qt.Key_End) by(contentHeight)
                else event.accepted = false
            }
            Column {
                id: page
                x: 18; y: 14
                width: parent.width - 42
                spacing: 14
                Text { width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: root.post.title; color: Theme.text; font { family: Theme.font; pixelSize: Theme.textHeadline; weight: Font.Medium } }
                Row {
                    spacing: 12
                    Text { anchors.verticalCenter: parent.verticalCenter; text: Theme.moment(root.post.date ?? 0); color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
                    PatchTag { visible: !!root.post.patch }
                }
                Repeater {
                    model: root.article
                    Item {
                        id: block
                        required property var modelData
                        width: page.width
                        height: modelData.image ? (picture.status === Image.Error ? 0 : picture.height) : words.implicitHeight
                        visible: height > 0
                        Text {
                            id: words
                            visible: !block.modelData.image
                            width: parent.width
                            wrapMode: Text.Wrap
                            textFormat: Text.RichText
                            text: block.modelData.html ?? ""
                            color: Theme.textDim
                            linkColor: Theme.blue
                            font { family: Theme.font; pixelSize: Theme.textBody }
                            onLinkActivated: link => Qt.openUrlExternally(link)
                            HoverHandler { enabled: parent.hoveredLink !== ""; cursorShape: Qt.PointingHandCursor }
                        }
                        Image {
                            id: picture
                            source: block.modelData.image ?? ""
                            asynchronous: true
                            sourceSize.width: 1400
                            fillMode: Image.PreserveAspectFit
                            width: Math.min(parent.width, implicitWidth)
                            height: status === Image.Ready && implicitWidth > 0 ? width * implicitHeight / implicitWidth : status === Image.Loading ? 180 : 0
                        }
                    }
                }
            }
        }
        Rectangle { anchors { fill: scroller; margins: 1 } radius: Theme.radiusLarge; color: "transparent"; border { width: 2; color: Theme.blue } visible: scroller.activeFocus && Input.device !== "mouse" }
    }
    Item {
        width: parent.width
        height: done.height
        Button { visible: !!root.post.url; kind: "text"; icon: Icons.open; text: qsTr("Open on Steam"); onClicked: Qt.openUrlExternally(root.post.url) }
        Button { id: done; anchors.right: parent.right; kind: "filled"; text: qsTr("Done"); onClicked: root.close() }
    }
}
