import QtQuick
import QtQuick.Window

// Artwork, loaded as large as it's shown. When that size changes, as from a window to the full
// screen, the picture that's there stays until the new one is ready.
Image {
    id: root
    property string path          // a file
    property string address       // or something else, such as a screenshot on the internet
    property real corner: 0
    property real dots: Screen.devicePixelRatio
    readonly property string key: path !== "" ? path : address
    readonly property bool ready: key !== "" && shown === key
    readonly property size wanted: Qt.size(Math.round(width * dots), Math.round(height * dots))
    property string shown         // the key of what can be seen
    property string asked
    property bool made: false

    function load() {
        later.stop()
        if (!made || (key !== "" && (wanted.width <= 0 || wanted.height <= 0))) return
        asked = key
        sourceSize = wanted
        source = path !== "" ? Theme.art(path, corner * dots) : address
        if (status === Image.Ready) shown = key // it was in memory
    }
    asynchronous: true
    onKeyChanged: { if (key !== shown) shown = ""; load() }
    onWantedChanged: if (ready) later.restart(); else load()
    onCornerChanged: if (ready) later.restart()
    onStatusChanged: if (status === Image.Ready && source.toString() !== "") shown = asked
    Component.onCompleted: {
        if (root["retainWhileLoading"] !== undefined) root["retainWhileLoading"] = true // Qt 6.8
        made = true
        load()
    }
    Timer { id: later; interval: 160; onTriggered: root.load() } // once it has stopped changing
}
