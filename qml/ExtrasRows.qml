import QtQuick
import QtQuick.Layouts

// The switches around a game. For one game each can also follow the default; without a
// `gameId` these are the defaults themselves.
ColumnLayout {
    id: root
    property string gameId
    readonly property bool forAll: gameId === ""
    readonly property var defaults: Library.extras
    readonly property var own: forAll ? defaults : Library.get(gameId, Library.revision).extras ?? {}
    readonly property var used: forAll ? defaults : Object.assign({}, defaults, own)
    readonly property var tools: Library.extraTools
    spacing: Theme.pad

    function set(key, value) { Library.setExtra(gameId, key, value) }
    function sizeText(s) { return s ? s.replace("x", " × ") : qsTr("The screen's") }
    function fpsText(n) { return n > 0 ? String(n) : qsTr("None") }
    function windowText(w) { return ({ x11: "X11", sdl: "SDL", wayland: "Wayland" })[w] ?? qsTr("Automatic") }
    function upscaleText(u) { return ({ fsr: "FSR", nis: "NIS", integer: qsTr("Whole pixels") })[u] ?? qsTr("Smooth") }

    component Toggle: SettingRow {
        id: toggle
        property string key
        property bool there: true
        enabled: there
        opacity: there ? 1 : 0.5
        Item {
            implicitWidth: root.forAll ? one.implicitWidth : three.implicitWidth
            implicitHeight: root.forAll ? one.implicitHeight : three.implicitHeight
            width: implicitWidth; height: implicitHeight
            Switch { id: one; visible: root.forAll; checked: !!root.used[toggle.key]; onToggled: root.set(toggle.key, checked ? undefined : true) }
            Segmented {
                id: three
                visible: !root.forAll
                options: [{ label: root.defaults[toggle.key] ? qsTr("Default (on)") : qsTr("Default (off)"), value: "" }, { label: qsTr("On"), value: "on" }, { label: qsTr("Off"), value: "off" }]
                current: root.own[toggle.key] === undefined ? "" : root.own[toggle.key] ? "on" : "off"
                onPicked: v => root.set(toggle.key, v === "" ? undefined : v === "on")
            }
        }
    }
    // One of several, as chips; the first follows the default
    component Choice: ColumnLayout {
        id: choice
        property string key
        property string title
        property var values: []
        property var show: v => v
        property var none: ""
        Layout.fillWidth: true
        spacing: 8
        Text { text: choice.title; color: Theme.text; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
        Flow {
            Layout.fillWidth: true
            spacing: 8
            Chip { visible: !root.forAll; text: qsTr("Default (%1)").arg(root.defaults[choice.key] ? choice.show(root.defaults[choice.key]) : choice.show(choice.none).toLowerCase()); checked: root.own[choice.key] === undefined; onClicked: root.set(choice.key, undefined) }
            Repeater {
                model: choice.values
                Chip {
                    required property var modelData
                    text: choice.show(modelData)
                    checked: root.forAll ? (root.used[choice.key] ?? choice.none) === modelData : root.own[choice.key] === modelData
                    onClicked: root.set(choice.key, root.forAll && modelData === choice.none ? undefined : modelData)
                }
            }
        }
    }

    Toggle { key: "hud"; title: "MangoHud"; there: !!root.tools.mangohud; description: there ? qsTr("Frame rate, temperatures and more, on top of the game.") : qsTr("Install mangohud to use it.") }
    Toggle { key: "gamemode"; title: "GameMode"; there: !!root.tools.gamemode; description: there ? qsTr("Feral's GameMode asks the system for more speed while the game runs.") : qsTr("Install gamemode to use it.") }
    Toggle { key: "gamescope"; title: "Gamescope"; there: !!root.tools.gamescope; description: there ? qsTr("Runs the game in a full-screen window of its own, which can also scale it up.") : qsTr("Install gamescope to use it.") }
    Choice { visible: !!root.tools.gamescope && !!root.used.gamescope; key: "size"; title: qsTr("Size the game sees"); values: ["", "1280x720", "1600x900", "1920x1080", "2560x1440"]; show: root.sizeText }
    Choice { visible: !!root.tools.gamescope && !!root.used.gamescope && !!root.used.size; key: "upscale"; title: qsTr("Scaling up"); values: ["", "fsr", "nis", "integer"]; show: root.upscaleText }
    Choice { visible: !!root.tools.gamescope && !!root.used.gamescope; key: "window"; title: qsTr("Gamescope's window"); values: ["", "x11", "sdl", "wayland"]; show: root.windowText }
    Text {
        Layout.fillWidth: true
        visible: !!root.tools.gamescope && !!root.used.gamescope
        text: qsTr("If games close right after starting, or no window shows up, try another one.")
        color: Theme.textMuted
        wrapMode: Text.Wrap
        font { family: Theme.font; pixelSize: Theme.textSmall }
    }
    Choice { key: "fps"; title: qsTr("Frames a second at most"); values: [0, 30, 40, 60, 75, 90, 120, 144, 165]; show: root.fpsText; none: 0 }
    Text {
        Layout.fillWidth: true
        visible: !root.tools.mangohud && !(root.tools.gamescope && root.used.gamescope)
        text: qsTr("Without MangoHud or Gamescope the limit only works in Windows games.")
        color: Theme.textMuted
        wrapMode: Text.Wrap
        font { family: Theme.font; pixelSize: Theme.textSmall }
    }
}
