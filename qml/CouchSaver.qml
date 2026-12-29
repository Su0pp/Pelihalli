import QtQuick
import QtQuick.Window

// What couch mode shows when nobody has touched anything for a while: the games' pictures, slowly
// taking turns. The name and the time change places with them, so nothing stays on one spot of the screen.
FocusScope {
    id: saver
    property bool shown: false
    property var list: [] // [{ picture, name }]
    property int at: 0
    property Item back    // had the focus before
    readonly property var now: list[at] ?? ({})

    function start() {
        const all = []
        for (const s of Library.captures.of("", 0)) if (!s.video) all.push({ picture: Theme.art(s.path, 0), name: s.name })
        const own = shuffled(all).slice(0, 60), games = []
        for (const g of Library.pictured(80)) games.push({ picture: Theme.art(g.hero, 0), name: g.name })
        list = shuffled(own.concat(games))
        if (!list.length) return
        at = 0
        back = Window.activeFocusItem
        shown = true
        forceActiveFocus()
        one.source = list[0].picture
        two.source = ""
        second = false
    }
    function stop() {
        if (!shown) return
        shown = false
        if (back) back.forceActiveFocus(); else focus = false
    }
    function shuffled(a) {
        const out = a.slice()
        for (let i = out.length - 1; i > 0; --i) { const j = Math.floor(Math.random() * (i + 1)); [out[i], out[j]] = [out[j], out[i]] }
        return out
    }
    property bool second: false

    visible: opacity > 0
    opacity: shown ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 900; easing.type: Easing.InOutQuad } }
    Keys.onPressed: event => event.accepted = true
    Keys.onReleased: event => event.accepted = true
    MouseArea { anchors.fill: parent; enabled: saver.shown; hoverEnabled: true; cursorShape: Qt.BlankCursor; acceptedButtons: Qt.AllButtons; onWheel: {} }

    Timer {
        interval: 14000
        running: saver.shown
        repeat: true
        onTriggered: {
            saver.at = (saver.at + 1) % saver.list.length
            const next = saver.second ? one : two
            next.source = saver.list[saver.at].picture
            saver.second = !saver.second
        }
    }

    Rectangle { anchors.fill: parent; color: "black" }
    component Slide: Image {
        id: slide
        property bool front
        anchors.fill: parent
        sourceSize: Qt.size(Math.round(width * Screen.devicePixelRatio), Math.round(height * Screen.devicePixelRatio))
        asynchronous: true
        opacity: front && status === Image.Ready ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 1800; easing.type: Easing.InOutQuad } }
        onSourceChanged: drift.restart()
        NumberAnimation on scale { id: drift; running: false; from: 1; to: 1.07; duration: 17000 }
    }
    Slide { id: one; front: saver.shown && !saver.second }
    Slide { id: two; front: saver.shown && saver.second }
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.rgba(0, 0, 0, 0.35) }
            GradientStop { position: 0.3; color: Qt.rgba(0, 0, 0, 0) }
            GradientStop { position: 0.7; color: Qt.rgba(0, 0, 0, 0) }
            GradientStop { position: 1; color: Qt.rgba(0, 0, 0, 0.55) }
        }
    }
    Column {
        readonly property int corner: saver.at % 4
        x: corner % 2 ? parent.width - width - 56 * Theme.couchZoom : 56 * Theme.couchZoom
        y: corner < 2 ? parent.height - height - 48 * Theme.couchZoom : 48 * Theme.couchZoom
        spacing: 4 * Theme.couchZoom
        Text {
            anchors.right: parent.corner % 2 ? parent.right : undefined
            text: clock.now.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
            color: "#e6ffffff"
            font { family: Theme.font; pixelSize: 54 * Theme.couchZoom; weight: Font.Medium }
            Timer { id: clock; property date now: new Date(); interval: 5000; running: saver.shown; repeat: true; triggeredOnStart: true; onTriggered: now = new Date() }
        }
        Text {
            anchors.right: parent.corner % 2 ? parent.right : undefined
            text: clock.now.toLocaleDateString(Qt.locale(), Locale.LongFormat)
            color: "#ccffffff"
            font { family: Theme.font; pixelSize: 24 * Theme.couchZoom }
        }
        Item { width: 1; height: 6 * Theme.couchZoom }
        Text {
            anchors.right: parent.corner % 2 ? parent.right : undefined
            width: Math.min(implicitWidth, saver.width * 0.6)
            elide: Text.ElideRight
            text: saver.now.name ?? ""
            color: "#b3ffffff"
            font { family: Theme.font; pixelSize: 20 * Theme.couchZoom }
        }
    }
}
