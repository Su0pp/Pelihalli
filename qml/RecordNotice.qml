import QtQuick
import QtQuick.Window

// Says over the game that a recording begins, before it does so it isn't in it, or how one ended.
Window {
    id: win
    property string text
    property bool bad: false
    property bool live: false
    property var then: null
    readonly property real unit: 0.87 * Math.max(0.9, Math.min(2.4, Screen.height / 1080))

    function show(what, kind, next) {
        text = what
        bad = kind === "bad"
        live = kind === "live"
        then = next ?? null
        Layer.put(win, "top", Math.round(Screen.height * 0.03))
        play.stop()
        pill.away = 1
        visible = true
        play.restart()
    }
    function cancel() { then = null; play.stop(); visible = false }

    transientParent: null
    flags: Qt.FramelessWindowHint | Qt.WindowTransparentForInput | Qt.WindowDoesNotAcceptFocus
    color: "transparent"
    title: "Pelihalli"
    width: Math.ceil(560 * unit)
    height: Math.ceil(120 * unit)

    SequentialAnimation {
        id: play
        PauseAnimation { duration: 80 }
        NumberAnimation { target: pill; property: "away"; to: 0; duration: 420; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springDefault }
        PauseAnimation { duration: win.live ? 900 : win.bad ? 7000 : 2600 }
        NumberAnimation { target: pill; property: "away"; to: 1; duration: 260; easing.type: Easing.InCubic }
        ScriptAction { script: { win.visible = false; gone.start() } }
    }
    Timer { id: gone; interval: 250; onTriggered: { const f = win.then; win.then = null; if (f) f() } } // until it's off the screen

    Item {
        anchors.verticalCenter: parent.verticalCenter
        width: 560; height: 120
        scale: win.unit
        transformOrigin: Item.Left
        Rectangle {
            id: pill
            property real away: 1
            x: 20 - (width + 40) * away
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(520, label.implicitWidth + 82)
            height: Math.max(56, label.height + 28)
            radius: 28
            color: Theme.surface
            border { width: 1; color: win.bad ? Theme.red : Theme.outline }
            Icon { x: 22; anchors.verticalCenter: parent.verticalCenter; size: 24; path: win.bad ? Icons.shieldAlert : win.live ? Icons.record : Icons.check; color: win.live || win.bad ? Theme.red : Theme.green }
            Text { id: label; x: 58; anchors.verticalCenter: parent.verticalCenter; width: Math.min(implicitWidth, 438); wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight; text: win.text; textFormat: Text.PlainText; color: Theme.text; font { family: Theme.font; pixelSize: 17 } }
        }
    }
}
