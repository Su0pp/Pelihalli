import QtQuick

// What the controller does in one game. The game gets a controller, keyboard and mouse made by Pelihalli.
Dialog {
    id: root
    property string gameId
    readonly property var game: Library.get(gameId, Library.revision)
    readonly property var layouts: Library.layouts
    readonly property var now: layouts.of(gameId, layouts.revision)
    readonly property bool steam: game.source === "steam"
    readonly property bool emulated: !!game.emulated
    readonly property bool can: !steam && !emulated && !Theme.isLauncher(game.source ?? "")
    readonly property bool sony: Input.padStyle === "playstation"
    signal copied()
    width: Math.min(760, maxWidth)
    title: qsTr("Controller layout")
    function edit(id) { gameId = id; layouts.look(); scroller.contentY = 0; open() }
    function change(what) { layouts.set(gameId, Object.assign({}, now, { on: true }, what)) }
    function assign(key, to) { const b = Object.assign({}, now.buttons); if (to === key) delete b[key]; else b[key] = to; change({ buttons: b }) }
    function stick(side, what) { change({ [side]: Object.assign({}, now[side], what) }) }

    // By position, and called what's written on the controller that's connected
    readonly property var marks: ({
        xbox: { a: "A", b: "B", x: "X", y: "Y", leftshoulder: "LB", rightshoulder: "RB", lefttrigger: "LT", righttrigger: "RT", back: "⧉", start: "☰", guide: "Xbox", leftstick: "LS", rightstick: "RS", misc1: qsTr("Share") },
        playstation: { a: "✕", b: "○", x: "□", y: "△", leftshoulder: "L1", rightshoulder: "R1", lefttrigger: "L2", righttrigger: "R2", back: "Share", start: "Options", guide: "PS", leftstick: "L3", rightstick: "R3", misc1: qsTr("Mic") },
        nintendo: { a: "B", b: "A", x: "Y", y: "X", leftshoulder: "L", rightshoulder: "R", lefttrigger: "ZL", righttrigger: "ZR", back: "−", start: "+", guide: qsTr("Home"), leftstick: "LS", rightstick: "RS", misc1: qsTr("Capture") }
    })
    readonly property var words: ({
        dpup: qsTr("D-pad up"), dpdown: qsTr("D-pad down"), dpleft: qsTr("D-pad left"), dpright: qsTr("D-pad right"), touchpad: qsTr("Touchpad pressed"),
        none: qsTr("Nothing"), "mouse:left": qsTr("Left click"), "mouse:right": qsTr("Right click"), "mouse:middle": qsTr("Middle click"), "mouse:back": qsTr("Mouse, back"), "mouse:forward": qsTr("Mouse, forward"), "wheel:up": qsTr("Wheel up"), "wheel:down": qsTr("Wheel down")
    })
    readonly property var keys: layouts.keys()
    readonly property var keyNames: keys.reduce((all, k) => { all[k.value] = k.label; return all }, {})
    function nameOf(b) { return marks[Input.padStyle][b] ?? words[b] ?? (keyNames[b] !== undefined ? qsTr("%1 key").arg(keyNames[b]) : b) }
    readonly property var sources: ["a", "b", "x", "y", "leftshoulder", "rightshoulder", "lefttrigger", "righttrigger", "dpup", "dpdown", "dpleft", "dpright", "leftstick", "rightstick", "back", "start"].concat(sony ? ["touchpad"] : ["misc1"])
    readonly property var padTargets: ["a", "b", "x", "y", "leftshoulder", "rightshoulder", "lefttrigger", "righttrigger", "dpup", "dpdown", "dpleft", "dpright", "leftstick", "rightstick", "back", "start", "guide"]
    readonly property var sticks: [{ label: qsTr("Left stick"), value: "left" }, { label: qsTr("Right stick"), value: "right" }, { label: qsTr("D-pad"), value: "dpad" }, { label: "W A S D", value: "wasd" }, { label: qsTr("Arrow keys"), value: "arrows" }, { label: qsTr("Mouse"), value: "mouse" }, { label: qsTr("Nothing"), value: "none" }]

    ContextMenu {
        id: menu
        property string key
        property Item from: null
        width: 260
        function ask(item, k) {
            key = k; from = item
            const used = root.now.buttons?.[k] ?? k
            const row = v => ({ text: root.nameOf(v), action: v, icon: v === used ? Icons.check : "" })
            items = [{ text: qsTr("As it is"), action: k, icon: used === k ? Icons.check : "" }, row("none"), { header: qsTr("Controller") }].concat(root.padTargets.filter(t => t !== k).map(row),
                [{ header: qsTr("Mouse") }], ["mouse:left", "mouse:right", "mouse:middle", "wheel:up", "wheel:down", "mouse:back", "mouse:forward"].map(row),
                [{ header: qsTr("Keyboard") }], root.keys.map(o => ({ text: o.label, action: o.value, icon: o.value === used ? Icons.check : "" })))
            openAt(item, 0, item.height + 6)
        }
        onTriggered: a => root.assign(key, a)
        onClosed: if (from) from.forceActiveFocus(Qt.TabFocusReason)
    }

    Text {
        width: parent.width
        visible: !root.can
        text: root.steam ? qsTr("Steam has layouts of its own for its games, with more to choose from than here. They're under Controller in the game's properties.")
            : root.emulated ? qsTr("Emulators have settings for controllers of their own, and go by the controller they know. Open the emulator from Settings, under Emulators, to change them.")
            : qsTr("Games of this launcher are started by it, so a layout can't reach them.")
        wrapMode: Text.Wrap
        color: Theme.textDim
        font { family: Theme.font; pixelSize: Theme.textBody }
    }
    Column {
        width: parent.width
        spacing: 12
        visible: root.can && !root.layouts.allowed
        Text {
            width: parent.width
            text: qsTr("For this Pelihalli has to be allowed to make a controller for the game. Steam's package usually takes care of that. Without it, run this once in a terminal:")
            wrapMode: Text.Wrap
            color: Theme.textDim
            font { family: Theme.font; pixelSize: Theme.textBody }
        }
        Rectangle {
            width: parent.width
            height: line.implicitHeight + 28
            radius: Theme.radiusMedium
            color: Theme.bg
            border { width: 1; color: Theme.outline }
            Text { id: line; anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; margins: 16 } text: root.layouts.command; color: Theme.text; wrapMode: Text.WrapAnywhere; font { family: Theme.font; pixelSize: Theme.textSmall } }
        }
        Row {
            spacing: 8
            Button { kind: "filled"; icon: Icons.copy; text: qsTr("Copy"); onClicked: { Library.copyText(root.layouts.command); root.copied() } }
            Button { icon: Icons.update; text: qsTr("Look again"); onClicked: root.layouts.look() }
        }
    }

    Flickable {
        id: scroller
        visible: root.can && root.layouts.allowed
        width: parent.width
        height: Math.min(content.implicitHeight, root.maxHeight - 170)
        contentHeight: content.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        WheelScroll { flickable: scroller }
        Column {
            id: content
            x: 4
            width: parent.width - 8
            topPadding: 4
            bottomPadding: 8
            spacing: 18
            SettingRow {
                id: head
                width: parent.width
                title: qsTr("A layout for %1").arg(root.game.name ?? "")
                description: qsTr("From its next start on. The game sees an Xbox controller, so it shows Xbox buttons, also with other controllers.")
                Switch { property Item navItem: head; checked: !!root.now.on; onToggled: root.layouts.set(root.gameId, Object.assign({}, root.now, { on: !root.now.on })) }
            }
            Flow {
                width: parent.width
                spacing: 8
                Repeater {
                    model: [{ id: "", name: qsTr("As it is"), icon: Icons.controller }, { id: "swapped", name: qsTr("Swap %1 %2 and %3 %4").arg(root.nameOf("a")).arg(root.nameOf("b")).arg(root.nameOf("x")).arg(root.nameOf("y")), icon: Icons.swap }, { id: "mouse", name: qsTr("WASD and mouse"), icon: Icons.mouse }, { id: "arrows", name: qsTr("Arrow keys"), icon: Icons.keyboardKeys }]
                    Button { required property var modelData; icon: modelData.icon; text: modelData.name; onClicked: root.layouts.set(root.gameId, root.layouts.preset(modelData.id)) }
                }
            }
            Rectangle { width: parent.width; height: 1; color: Theme.outline }
            Grid {
                width: parent.width
                columns: 2
                columnSpacing: 28
                rowSpacing: 8
                opacity: root.now.on ? 1 : 0.6
                Repeater {
                    model: root.sources
                    Item {
                        id: row
                        required property string modelData
                        readonly property string to: root.now.buttons?.[modelData] ?? ""
                        width: (parent.width - 28) / 2
                        height: 40
                        Rectangle {
                            id: mark
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.max(34, label.implicitWidth + 20); height: 32; radius: 16
                            color: Theme.surfaceHighest
                            border { width: 1; color: Theme.outline }
                            Text { id: label; anchors.centerIn: parent; text: root.nameOf(row.modelData); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textSmall; weight: Font.DemiBold } }
                        }
                        Button {
                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                            kind: row.to ? "tonal" : "text"
                            icon: Icons.chevronDown
                            text: row.to ? root.nameOf(row.to) : qsTr("As it is")
                            onClicked: menu.ask(this, row.modelData)
                        }
                    }
                }
            }
            Rectangle { width: parent.width; height: 1; color: Theme.outline }
            Repeater {
                model: ["left", "right"]
                Column {
                    id: side
                    required property string modelData
                    readonly property var it: root.now[modelData] ?? ({ to: "", dead: 0 })
                    width: content.width
                    spacing: 8
                    SettingRow {
                        id: which
                        width: parent.width
                        title: side.modelData === "left" ? qsTr("Left stick") : qsTr("Right stick")
                        Picker { row: which; options: root.sticks.map(s => s.value === side.modelData ? { label: qsTr("As it is"), value: "" } : s); current: side.it.to; onPicked: v => root.stick(side.modelData, { to: v }) }
                    }
                    Item {
                        width: parent.width
                        height: 36
                        Text { id: dz; anchors.verticalCenter: parent.verticalCenter; width: 190; text: qsTr("Dead zone"); color: Theme.textDim; font { family: Theme.font; pixelSize: Theme.textBody } }
                        Slider { anchors { left: dz.right; right: many.left; rightMargin: 14; verticalCenter: parent.verticalCenter } from: 0; to: 60; stepSize: 1; value: side.it.dead; onMoved: v => root.stick(side.modelData, { dead: Math.round(v) }) }
                        Text { id: many; anchors { right: parent.right; verticalCenter: parent.verticalCenter } width: 48; horizontalAlignment: Text.AlignRight; text: qsTr("%1 %").arg(side.it.dead); color: Theme.textDim; font { family: Theme.font; pixelSize: Theme.textBody; features: ({ "tnum": 1 }) } }
                    }
                }
            }
            Item {
                width: parent.width
                height: 36
                visible: root.now.left?.to === "mouse" || root.now.right?.to === "mouse"
                Text { id: sp; anchors.verticalCenter: parent.verticalCenter; width: 190; text: qsTr("Speed of the mouse"); color: Theme.textDim; font { family: Theme.font; pixelSize: Theme.textBody } }
                Slider { anchors { left: sp.right; right: fast.left; rightMargin: 14; verticalCenter: parent.verticalCenter } from: 1; to: 100; stepSize: 1; value: root.now.speed ?? 50; onMoved: v => root.change({ speed: Math.round(v) }) }
                Text { id: fast; anchors { right: parent.right; verticalCenter: parent.verticalCenter } width: 48; horizontalAlignment: Text.AlignRight; text: root.now.speed ?? 50; color: Theme.textDim; font { family: Theme.font; pixelSize: Theme.textBody; features: ({ "tnum": 1 }) } }
            }
            Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("A stick that moves by itself needs a larger dead zone. Changes count at once, also while the game is on."); color: Theme.textFaint; font { family: Theme.font; pixelSize: Theme.textSmall } }
        }
    }
    Item {
        width: parent.width
        height: done.height
        Button { visible: root.steam; icon: Icons.steam; text: qsTr("Open its properties"); onClicked: Qt.openUrlExternally("steam://gameproperties/" + root.game.sourceId) }
        Button { id: done; anchors.right: parent.right; kind: "filled"; text: qsTr("Done"); onClicked: root.close() }
    }
}
