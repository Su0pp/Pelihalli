import QtQuick
import QtQuick.Window

// Picks a game by chance.
Dialog {
    id: root
    property string pool: "never"
    property string gameId
    property var left: 0 // covers still to flick past
    readonly property var game: Library.get(gameId, Library.revision)
    readonly property var pools: [
        { label: qsTr("Want to play"), value: "next", rule: { status: "next" } },
        { label: qsTr("Never played"), value: "never", rule: { played: "never" } },
        { label: qsTr("Installed"), value: "installed", rule: { installed: true } },
        { label: qsTr("Anything"), value: "all", rule: {} }]
    signal chosen(string id)
    width: 560
    title: qsTr("Surprise me")
    initial: again

    function begin() {
        if (Library.collections.countFor({ status: "next" }) > 0 && gameId === "") pool = "next"
        gameId = ""
        open()
        spin()
    }
    function spin() { left = 9; timer.interval = 60; timer.restart() }
    function step() {
        gameId = Library.collections.surprise(pools.find(p => p.value === pool).rule, gameId)
        left -= 1
        if (left > 0 && gameId !== "") { timer.interval *= 1.28; timer.restart() } else left = 0
    }
    Timer { id: timer; onTriggered: root.step() }
    onClosed: { timer.stop(); left = 0 }

    Segmented { anchors.horizontalCenter: parent.horizontalCenter; options: root.pools; current: root.pool; onPicked: v => { root.pool = v; root.gameId = ""; root.spin() } }
    Item {
        width: parent.width
        height: Math.min(340, root.maxHeight - 300)
        Rectangle {
            id: cover
            anchors.centerIn: parent
            height: parent.height - 24
            width: height / 1.5
            radius: Theme.radiusLarge
            color: Theme.surfaceHighest
            visible: root.gameId !== ""
            scale: root.left > 0 ? 0.94 : 1
            Behavior on scale { NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springDefault } }
            Text {
                anchors { fill: parent; margins: 16 }
                text: root.game.name ?? ""
                color: Theme.nameColor(text)
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                wrapMode: Text.Wrap
                visible: picture.status !== Image.Ready
                font { family: Theme.font; pixelSize: Theme.textTitle; weight: Font.Medium }
            }
            Image { id: picture; anchors.fill: parent; source: root.game.cover ? Theme.art(root.game.cover, Theme.radiusLarge * Screen.devicePixelRatio * Theme.zoom) : ""; sourceSize: Qt.size(Math.round(width * Screen.devicePixelRatio * Theme.zoom), Math.round(height * Screen.devicePixelRatio * Theme.zoom)) }
        }
        Text { anchors.centerIn: parent; visible: root.gameId === "" && root.left === 0; text: qsTr("There's nothing to choose from here"); color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textBody } }
    }
    Column {
        width: parent.width
        spacing: 4
        opacity: root.left > 0 ? 0 : 1
        Behavior on opacity { NumberAnimation { duration: Theme.fast } }
        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: root.game.name ?? " "; color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textTitle; weight: Font.Medium } }
        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: root.gameId === "" ? " " : Theme.sourceName(root.game.source) + "  ·  " + Theme.duration(root.game.playtime ?? 0); color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
    }
    Row {
        anchors.right: parent.right
        spacing: 8
        Button { kind: "text"; text: qsTr("Close"); onClicked: root.close() }
        Button { id: again; icon: Icons.dice; text: qsTr("Another"); onClicked: if (root.left === 0) root.spin() }
        Button { kind: "filled"; icon: Icons.right; text: qsTr("Show it"); enabled: root.gameId !== "" && root.left === 0; onClicked: { const id = root.gameId; root.close(); root.chosen(id) } }
    }
}
