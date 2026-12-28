import QtQuick
import QtQuick.Window

// What comes in from the left over a game when something was achieved: first its picture, which then
// opens into a card. A rare one has a golden edge. Several take turns.
Window {
    id: win
    property var waiting: []
    property var now: ({ name: "" })
    readonly property bool rare: !!now.rare
    // Made for a screen of 1080 lines, and then a bit smaller
    readonly property real unit: 0.78 * Math.max(0.9, Math.min(2.4, Screen.height / 1080))
    readonly property color gold: "#ffd479"
    readonly property color accent: rare ? gold : Theme.blue

    function show(what) {
        waiting = waiting.concat([what])
        if (!visible) next()
    }
    function next() {
        if (!waiting.length) return
        now = waiting[0]
        waiting = waiting.slice(1)
        Layer.put(win, Settings.achievementPlace, Math.round(Screen.height * 0.03))
        card.open = 0
        card.away = 1
        sheen.at = -0.4
        visible = true
        play.restart()
    }

    transientParent: null // it's there without the main window as well
    flags: Qt.FramelessWindowHint | Qt.WindowTransparentForInput | Qt.WindowDoesNotAcceptFocus
    color: "transparent"
    title: "Pelihalli"
    width: Math.ceil(620 * unit)
    height: Math.ceil(168 * unit)

    SequentialAnimation {
        id: play
        PauseAnimation { duration: 120 } // until it's on the screen
        ScriptAction { script: Library.chime(win.rare) }
        NumberAnimation { target: card; property: "away"; to: 0; duration: 620; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springDefault }
        ParallelAnimation {
            NumberAnimation { target: card; property: "open"; to: 1; duration: 620; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springDefault }
            SequentialAnimation {
                PauseAnimation { duration: 420 }
                NumberAnimation { target: sheen; property: "at"; to: 1.4; duration: win.rare ? 1100 : 1; easing.type: Easing.InOutQuad }
            }
        }
        PauseAnimation { duration: win.rare ? 6000 : 5200 }
        NumberAnimation { target: card; property: "open"; to: 0; duration: 380; easing.type: Easing.InOutCubic }
        NumberAnimation { target: card; property: "away"; to: 1; duration: 320; easing.type: Easing.InCubic }
        ScriptAction { script: { win.visible = false; pause.start() } } // a game may draw straight to the screen again
    }
    Timer { id: pause; interval: 350; onTriggered: win.next() }

    Item {
        id: card
        property real open: 0
        property real away: 1
        readonly property real small: 104
        readonly property real wide: Math.min(588, 128 + Math.max(name.implicitWidth, about.implicitWidth, foot.implicitWidth, head.implicitWidth) + 34)
        width: small + (wide - small) * open
        height: small + (Math.max(small, words.implicitHeight + 32) - small) * open
        x: 20 - (small + 60) * away
        anchors.verticalCenter: parent.verticalCenter
        transformOrigin: Item.Left
        scale: win.unit

        Rectangle {
            id: panel
            anchors.fill: parent
            radius: 36
            color: Theme.surface
            border { width: win.rare ? 2.5 : 1; color: win.rare ? win.gold : Theme.outline }
        }
        ExpressiveShape {
            id: badge
            x: 12
            anchors.verticalCenter: parent.verticalCenter
            width: 80; height: 80
            color: Theme.tint(win.accent, 0.2)
            lobesA: win.rare ? 12 : 8; depthA: 0.09
            spin: card.away * -140
        }
        NetImage {
            id: picture
            anchors { fill: badge; margins: 11 }
            visible: ready
            radius: 18
            source: win.now.picture ? Theme.file(win.now.picture) : ""
        }
        Icon { anchors.centerIn: badge; visible: !picture.ready; path: Icons.trophy; size: 38; color: win.accent }
        Item {
            anchors { left: parent.left; leftMargin: 108; right: parent.right; rightMargin: 22; top: parent.top; bottom: parent.bottom }
            clip: true
            opacity: Math.max(0, (card.open - 0.35) / 0.65)
            Column {
                id: words
                anchors.verticalCenter: parent.verticalCenter
                width: card.wide - 130
                spacing: 2
                Text { id: head; text: win.rare ? qsTr("Rare achievement") : qsTr("Achievement unlocked"); color: win.accent; font { family: Theme.font; pixelSize: 14; weight: Font.Medium } }
                Text { id: name; width: parent.width; text: win.now.name; textFormat: Text.PlainText; color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: 21; weight: Font.Medium } }
                Text { id: about; width: parent.width; visible: text !== ""; text: win.now.text ?? ""; textFormat: Text.PlainText; color: Theme.textDim; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; font { family: Theme.font; pixelSize: 15 } }
                Text { id: foot; width: parent.width; text: [win.now.players ?? "", win.now.game ?? ""].filter(t => t).join("  ·  "); textFormat: Text.PlainText; color: Theme.textMuted; elide: Text.ElideRight; font { family: Theme.font; pixelSize: 13 } }
            }
        }
        // A light that goes over a rare one once
        Item {
            id: sheen
            property real at: -0.4
            anchors { fill: parent; margins: 3 }
            clip: true
            visible: win.rare && at > -0.4 && at < 1.4
            Rectangle {
                x: sheen.at * sheen.width - width / 2
                y: -sheen.height / 2
                width: 60; height: sheen.height * 2
                rotation: 20
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: "transparent" }
                    GradientStop { position: 0.5; color: Theme.tint(win.gold, 0.28) }
                    GradientStop { position: 1; color: "transparent" }
                }
            }
        }
    }
}
