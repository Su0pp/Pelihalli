import QtQuick
import QtQuick.Window

// What opens over a game: the time, how long it has been on, how busy the computer is, batteries, what's playing,
// how loud it is, its achievements, notes about it, a screenshot, a recording, and closing it.
Window {
    id: win
    property string gameId: ""
    property bool open: false     // also while it steps aside for a screenshot
    property string panel: ""     // "", "achievements", "notes", "states", "sound" or "close"
    property alias keyboard: osk  // used by NotePad
    readonly property var recorder: Library.recorder
    property string note: ""
    readonly property var game: Library.get(gameId, Library.revision)
    readonly property var media: Library.media.now
    readonly property var volume: Library.volume
    readonly property var earned: Library.achievements.of(gameId, Library.achievements.revision)
    readonly property bool hasEarned: (earned.total ?? 0) > 0
    property date now: new Date()
    property int seconds: 0
    // Made for a screen of 1080 lines, and then a bit smaller
    readonly property real unit: 0.87 * Math.max(0.8, Math.min(2.4, height / 1080))
    signal closeGame(string id)
    signal record()
    signal replay()

    function toggle(id) { if (open) leave(); else enter(id) }
    function enter(id) {
        gameId = id
        panel = ""
        note = ""
        refresh()
        Library.achievements.open(id)
        Library.media.watching = true
        Library.volume.watching = true
        Library.performance.watching = true
        Library.batteries.watching = true
        Layer.cover(win)
        open = true
        visible = true
        requestActivate()
        back.forceActiveFocus(Qt.TabFocusReason)
    }
    function leave(atOnce) {
        open = false
        if (atOnce) visible = false // it isn't over the game any more
        Library.media.watching = false
        Library.volume.watching = false
        Library.performance.watching = false
        Library.batteries.watching = false
        Library.notes.flush()
        osk.close()
        going.start()
    }
    function refresh() { now = new Date(); seconds = Library.sessionSeconds(gameId); Input.lookBattery() }
    function say(text) { note = text; hush.restart() }
    function shoot() { visible = false; shutter.start() }
    function shot(text) { if (!open) return; visible = true; requestActivate(); say(text); camera.forceActiveFocus(Qt.TabFocusReason) }
    function show(p) {
        panel = panel === p ? "" : p
        if (panel === "achievements") { list.currentIndex = 0; list.positionViewAtBeginning(); list.forceActiveFocus() }
        else if (panel === "notes") pad.focusNote()
        else if (panel === "states") saved.start()
        else if (panel === "sound") Nav.first(sounds)
        else if (panel === "close") stay.forceActiveFocus(Qt.TabFocusReason)
        else (p === "close" ? quit : p === "notes" ? scribble : p === "sound" ? tuner : p === "states" ? bank : trophies).forceActiveFocus(Qt.TabFocusReason)
    }
    readonly property var busy: Library.performance.now
    function degrees(t) { return t > 0 ? qsTr("%1 °C").arg(t) : "" }
    function gigabytes(used, all) { return qsTr("%1 / %2 GB").arg(Number(used ?? 0).toLocaleString(Qt.locale(), "f", 1)).arg(Math.round(all ?? 0)) }
    // The controller that's in use comes from Input, which knows more kinds of them than the system does
    readonly property var cells: {
        const kinds = { laptop: [qsTr("Computer"), Icons.laptop], gamepad: [qsTr("Controller"), Icons.gamepad], headset: [qsTr("Headset"), Icons.headset], mouse: [qsTr("Mouse"), Icons.mouse], keyboard: [qsTr("Keyboard"), Icons.keyboardKeys], phone: [qsTr("Phone"), Icons.phone], other: [qsTr("Device"), Icons.battery] }
        const own = Input.padBattery >= 0
        const all = (own ? [{ kind: "gamepad", model: "", percent: Input.padBattery, charging: Input.padCharging }] : []).concat(Library.batteries.all.filter(b => !own || b.kind !== "gamepad"))
        return all.slice(0, 7).map(b => ({ name: b.model !== "" && (b.kind === "other" || all.filter(o => o.kind === b.kind).length > 1) ? b.model : kinds[b.kind][0], icon: kinds[b.kind][1], percent: b.percent, charging: b.charging }))
    }
    function clock(s) { const m = Math.floor(s / 60), r = String(Math.floor(s % 60)).padStart(2, "0"); return m < 60 ? m + ":" + r : Math.floor(m / 60) + ":" + String(m % 60).padStart(2, "0") + ":" + r }
    function hours(s) { return s < 3600 ? qsTr("%1 min").arg(Math.floor(s / 60)) : qsTr("%1 h %2 min").arg(Math.floor(s / 3600)).arg(Math.floor(s % 3600 / 60)) }

    transientParent: null
    flags: Qt.FramelessWindowHint
    color: "transparent"
    title: "Pelihalli"
    width: Screen.width
    height: Screen.height

    Timer { interval: 1000; repeat: true; running: win.open; onTriggered: win.refresh() }
    Timer { id: going; interval: 200; onTriggered: if (!win.open) win.visible = false }
    Timer { id: hush; interval: 4000; onTriggered: win.note = "" }
    Timer { id: shutter; interval: 350; onTriggered: { late.start(); Library.captures.take() } } // until it's off the screen
    Timer { id: late; interval: 6000; onTriggered: if (win.open && !win.visible) win.shot("") } // so it always comes back
    Connections { target: Library.captures; function onTaken() { late.stop(); win.shot(qsTr("Screenshot saved")) } }

    Rectangle {
        anchors.fill: parent
        color: Theme.bgDark
        opacity: win.open ? 0.72 : 0
        Behavior on opacity { NumberAnimation { duration: 180 } }
        MouseArea { anchors.fill: parent; onClicked: win.panel !== "" ? win.show(win.panel) : win.leave() }
    }

    FocusScope {
        id: stage
        focus: true
        width: win.width / win.unit
        height: win.height / win.unit
        scale: win.unit
        transformOrigin: Item.TopLeft
        opacity: win.open ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 180 } }
        Keys.onPressed: event => {
            event.accepted = true
            if (event.key === Qt.Key_Escape) { if (win.panel !== "") win.show(win.panel); else win.leave() }
            else if (event.key === Qt.Key_F17 || event.key === Qt.Key_Backtab) win.leave()
            else if (event.key === Qt.Key_MediaTogglePlayPause || event.key === Qt.Key_F13) Library.media.toggle()
            else event.accepted = Nav.move(win.panel === "close" ? asking : stage, event.key)
        }

        Column {
            anchors { left: parent.left; top: parent.top; margins: 56 }
            spacing: 2
            Text { text: win.now.toLocaleTimeString(Qt.locale(), Locale.ShortFormat); color: Theme.text; font { family: Theme.font; pixelSize: 56; weight: Font.Medium } }
            Text { text: win.now.toLocaleDateString(Qt.locale(), Locale.LongFormat); color: Theme.textDim; font { family: Theme.font; pixelSize: 20 } }
            Item { width: 1; height: 20 }
            Rectangle {
                visible: Object.keys(win.busy).length > 0
                width: 348
                height: meters.height + 36
                radius: Theme.radiusXL
                color: Theme.surface
                border { width: 1; color: Theme.outlineDim }
                Column {
                    id: meters
                    x: 24; y: 20
                    spacing: 6
                    Row {
                        bottomPadding: 8
                        visible: win.busy.fps !== undefined
                        spacing: 12
                        Text { id: rate; text: win.busy.fps ?? ""; color: Theme.text; font { family: Theme.font; pixelSize: 40; weight: Font.Medium; features: ({ "tnum": 1 }) } }
                        Column {
                            anchors.verticalCenter: rate.verticalCenter
                            Text { text: qsTr("frames a second"); color: Theme.textDim; font { family: Theme.font; pixelSize: 15 } }
                            Text { text: qsTr("average %1, lowest %2 this minute").arg(win.busy.average ?? 0).arg(win.busy.lowest ?? 0); color: Theme.textMuted; font { family: Theme.font; pixelSize: 14 } }
                        }
                    }
                    Text {
                        visible: Settings.overlayFps && Library.performance.canMeasure && win.busy.fps === undefined
                        width: parent.width; bottomPadding: 8
                        wrapMode: Text.WordWrap
                        text: qsTr("No frame rate from this game")
                        color: Theme.textMuted; font { family: Theme.font; pixelSize: 14 }
                    }
                    Meter { visible: win.busy.gpu !== undefined; name: qsTr("Graphics card"); value: qsTr("%1 %").arg(win.busy.gpu ?? 0); more: win.degrees(win.busy.gpuTemp); level: (win.busy.gpu ?? 0) / 100; tint: Theme.green }
                    Meter { visible: win.busy.vram !== undefined; name: qsTr("Its memory"); value: win.gigabytes(win.busy.vram, win.busy.vramTotal); level: (win.busy.vram ?? 0) / (win.busy.vramTotal || 1); tint: Theme.green }
                    Meter { visible: win.busy.cpu !== undefined; name: qsTr("Processor"); value: qsTr("%1 %").arg(win.busy.cpu ?? 0); more: win.degrees(win.busy.cpuTemp); level: (win.busy.cpu ?? 0) / 100; tint: Theme.blue }
                    Meter { visible: win.busy.memory !== undefined; name: qsTr("Memory"); value: win.gigabytes(win.busy.memory, win.busy.memoryTotal); level: (win.busy.memory ?? 0) / (win.busy.memoryTotal || 1); tint: Theme.purple }
                }
            }
        }
        Column {
            anchors { right: parent.right; top: parent.top; margins: 56 }
            spacing: 8
            Image {
                id: logo
                anchors.right: parent.right
                visible: status === Image.Ready
                source: win.game.logo ? Theme.file(win.game.logo) : ""
                asynchronous: true
                fillMode: Image.PreserveAspectFit
                horizontalAlignment: Image.AlignRight
                sourceSize: Qt.size(720, 240)
                width: 360
                height: Math.min(110, implicitWidth > 0 ? width * implicitHeight / implicitWidth : 0)
            }
            Text { anchors.right: parent.right; visible: !logo.visible; width: Math.min(implicitWidth, 720); elide: Text.ElideRight; text: win.game.name ?? ""; textFormat: Text.PlainText; color: Theme.text; font { family: Theme.font; pixelSize: 34; weight: Font.Medium } }
            Text { anchors.right: parent.right; text: qsTr("%1 this time").arg(win.hours(win.seconds)) + "  ·  " + qsTr("%1 in all").arg(Theme.duration(win.game.playtime ?? 0)); color: Theme.textDim; font { family: Theme.font; pixelSize: 18 } }
            Repeater {
                model: win.cells
                Row {
                    id: cell
                    required property var modelData
                    readonly property bool low: modelData.percent <= 25 && !modelData.charging
                    anchors.right: parent.right
                    spacing: 6
                    Icon { anchors.verticalCenter: parent.verticalCenter; size: 20; path: cell.modelData.icon; color: Theme.textMuted }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("%1  %2 %").arg(cell.modelData.name).arg(cell.modelData.percent); textFormat: Text.PlainText; color: cell.low ? Theme.orange : Theme.textDim; font { family: Theme.font; pixelSize: 18 } }
                    Icon { anchors.verticalCenter: parent.verticalCenter; size: 20; path: cell.modelData.charging ? Icons.batteryCharging : cell.low ? Icons.batteryLow : cell.modelData.percent >= 90 ? Icons.batteryFull : Icons.battery; color: cell.low ? Theme.orange : Theme.textDim }
                }
            }
        }

        // What there is to achieve
        Rectangle {
            id: sheet
            anchors { horizontalCenter: parent.horizontalCenter; bottom: cards.top; bottomMargin: 24; top: parent.top; topMargin: 190 }
            width: 760
            radius: Theme.radiusXL
            color: Theme.surface
            border { width: 1; color: Theme.outline }
            visible: win.panel === "achievements"
            Text { id: sum; anchors { left: parent.left; top: parent.top; margins: 24 } text: qsTr("%1 of %2").arg(win.earned.done ?? 0).arg(win.earned.total ?? 0); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textTitle; weight: Font.Medium } }
            AchievementBar { id: bar; anchors { left: parent.left; right: parent.right; top: sum.bottom; leftMargin: 24; rightMargin: 24; topMargin: 12 } done: win.earned.done ?? 0; total: win.earned.total ?? 1 }
            ListView {
                id: list
                property bool navigable: visible && count > 0
                property Item navItem: currentItem
                property var seen: ({}) // hidden ones that were looked at
                anchors { left: parent.left; right: parent.right; top: bar.bottom; bottom: parent.bottom; margins: 24; topMargin: 16 }
                clip: true
                spacing: 8
                boundsBehavior: Flickable.StopAtBounds
                highlightMoveDuration: 140
                model: win.panel === "achievements" ? win.earned.items.length : 0
                WheelScroll { flickable: list }
                function reveal(i) { const e = win.earned.items[i]; if (e && e.hidden) seen = Object.assign({ [e.key]: true }, seen) }
                Keys.onReturnPressed: event => { if (!event.isAutoRepeat) reveal(currentIndex) }
                Keys.onEnterPressed: reveal(currentIndex)
                Keys.onPressed: event => {
                    const step = event.key === Qt.Key_PageDown ? 5 : event.key === Qt.Key_PageUp ? -5 : 0
                    if (step) { currentIndex = Math.max(0, Math.min(count - 1, currentIndex + step)); event.accepted = true }
                }
                delegate: AchievementRow {
                    required property int index
                    width: list.width
                    entry: win.earned.items[index] ?? ({ name: "", text: "", rarity: -1, worth: "" })
                    revealed: !!list.seen[entry.key]
                    current: list.activeFocus && ListView.isCurrentItem
                    onChosen: { list.currentIndex = index; list.reveal(index) }
                }
            }
        }

        Rectangle {
            anchors.fill: sheet
            radius: Theme.radiusXL
            color: Theme.surface
            border { width: 1; color: Theme.outline }
            visible: win.panel === "notes"
            MouseArea { anchors.fill: parent }
            NoteBox { id: pad; prominent: true; textSize: 17; gameId: win.gameId; anchors { fill: parent; margins: 24; topMargin: 20 } }
        }

        Rectangle {
            anchors { fill: sheet; leftMargin: -80; rightMargin: -80 }
            radius: Theme.radiusXL
            color: Theme.surface
            border { width: 1; color: Theme.outline }
            visible: win.panel === "states"
            MouseArea { anchors.fill: parent }
            StatesPanel { id: saved; gameId: win.gameId; anchors { fill: parent; margins: 24 } onDone: win.leave() }
        }

        Rectangle {
            anchors { horizontalCenter: parent.horizontalCenter; bottom: cards.top; bottomMargin: 24 }
            width: 560
            height: sounds.implicitHeight + 110
            radius: Theme.radiusXL
            color: Theme.surface
            border { width: 1; color: Theme.outline }
            visible: win.panel === "sound"
            MouseArea { anchors.fill: parent }
            Text { id: heard; anchors { left: parent.left; top: parent.top; margins: 24 } text: qsTr("What's heard in recordings"); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textTitle; weight: Font.Medium } }
            SoundRows { id: sounds; anchors { left: parent.left; right: parent.right; top: heard.bottom; margins: 24; topMargin: 20 } }
        }

        Row {
            id: cards
            anchors { horizontalCenter: parent.horizontalCenter; bottom: buttons.top; bottomMargin: 24 }
            spacing: 20
            Rectangle {
                id: player
                readonly property bool there: !!win.media.title
                visible: there
                width: 560; height: 184
                radius: Theme.radiusXL
                color: Theme.surface
                border { width: 1; color: Theme.outlineDim }
                Item {
                    id: art
                    x: 20; y: 20
                    width: 76; height: 76
                    // Drawn as large as it is on the screen, as pictures with round corners aren't scaled well
                    NetImage {
                        width: Math.round(76 * win.unit); height: width
                        scale: 1 / win.unit
                        transformOrigin: Item.TopLeft
                        radius: 18 * win.unit
                        sourceWidth: Math.ceil(width * Screen.devicePixelRatio)
                        sourceHeight: sourceWidth // covers from videos are wide
                        source: win.media.art ?? ""
                    }
                }
                Column {
                    anchors { left: art.right; leftMargin: 18; right: controls.left; rightMargin: 16; verticalCenter: art.verticalCenter }
                    spacing: 3
                    Text { width: parent.width; text: win.media.title ?? ""; textFormat: Text.PlainText; color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: 18; weight: Font.Medium } }
                    Text { width: parent.width; visible: text !== ""; text: win.media.artist ?? ""; textFormat: Text.PlainText; color: Theme.textDim; elide: Text.ElideRight; font { family: Theme.font; pixelSize: 15 } }
                    Text { width: parent.width; visible: text !== ""; text: win.media.player ?? ""; textFormat: Text.PlainText; color: Theme.textMuted; elide: Text.ElideRight; font { family: Theme.font; pixelSize: 13 } }
                }
                Row {
                    id: controls
                    anchors { right: parent.right; rightMargin: 20; verticalCenter: art.verticalCenter }
                    spacing: 8
                    height: 48
                    IconButton { anchors.verticalCenter: parent.verticalCenter; visible: Library.media.players > 1; icon: Icons.swap; tip: qsTr("Another player"); onClicked: Library.media.another() }
                    IconButton { anchors.verticalCenter: parent.verticalCenter; icon: Icons.previousTrack; opacity: win.media.previous ? 1 : 0.4; onClicked: Library.media.previous() }
                    IconButton { size: 48; iconSize: 26; checked: true; icon: win.media.playing ? Icons.pause : Icons.play; onClicked: Library.media.toggle() }
                    IconButton { anchors.verticalCenter: parent.verticalCenter; icon: Icons.nextTrack; opacity: win.media.next ? 1 : 0.4; onClicked: Library.media.next() }
                }
                Item {
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 20; bottomMargin: 10 }
                    height: 44
                    visible: (win.media.length ?? 0) > 0
                    Text { id: passed; anchors { left: parent.left; verticalCenter: parent.verticalCenter } width: Math.max(implicitWidth, 40); text: win.clock(win.media.position ?? 0); color: Theme.textDim; font { family: Theme.font; pixelSize: 14; features: ({ "tnum": 1 }) } }
                    Slider {
                        anchors { left: passed.right; leftMargin: 12; right: whole.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                        navigable: !!win.media.seekable
                        enabled: navigable
                        from: 0; to: Math.max(1, win.media.length ?? 1); stepSize: 5
                        value: win.media.position ?? 0
                        accent: Theme.purple
                        onMoved: v => Library.media.seek(v)
                    }
                    Text { id: whole; anchors { right: parent.right; verticalCenter: parent.verticalCenter } text: win.clock(win.media.length ?? 0); color: Theme.textDim; font { family: Theme.font; pixelSize: 14; features: ({ "tnum": 1 }) } }
                }
            }
            Rectangle {
                visible: win.volume.all >= 0
                width: 460; height: 184
                radius: Theme.radiusXL
                color: Theme.surface
                border { width: 1; color: Theme.outlineDim }
                Column {
                    anchors { left: parent.left; right: parent.right; margins: 22; verticalCenter: parent.verticalCenter }
                    Repeater {
                        model: [{ key: "all", name: qsTr("Everything"), color: Theme.blue }, { key: "game", name: qsTr("Game"), color: Theme.green }, { key: "music", name: qsTr("Music"), color: Theme.purple }]
                        Item {
                            id: level
                            required property var modelData
                            readonly property int value: win.volume[modelData.key]
                            visible: value >= 0
                            width: parent.width
                            height: 52
                            Text { id: what; anchors.verticalCenter: parent.verticalCenter; width: 92; text: level.modelData.name; color: Theme.textDim; elide: Text.ElideRight; font { family: Theme.font; pixelSize: 15 } }
                            Slider {
                                anchors { left: what.right; right: much.left; rightMargin: 14; verticalCenter: parent.verticalCenter }
                                from: 0; to: 100; stepSize: 2
                                value: Math.min(100, level.value)
                                accent: level.modelData.color
                                onMoved: v => win.volume.set(level.modelData.key, v)
                            }
                            Text { id: much; anchors { right: parent.right; verticalCenter: parent.verticalCenter } width: 44; horizontalAlignment: Text.AlignRight; text: qsTr("%1 %").arg(level.value); color: Theme.textDim; font { family: Theme.font; pixelSize: 14 } }
                        }
                    }
                }
            }
        }

        Row {
            id: buttons
            anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 56 }
            spacing: 12
            Button { id: back; kind: "filled"; large: true; icon: Icons.play; text: qsTr("Back to the game"); onClicked: win.leave() }
            Button { id: camera; visible: Library.captures.canTake; large: true; icon: Icons.camera; text: qsTr("Screenshot"); onClicked: win.shoot() }
            Button {
                visible: win.recorder.works
                large: true
                icon: win.recorder.recording ? Icons.stop : Icons.record
                text: win.recorder.saving ? qsTr("Saving…") : win.recorder.recording ? qsTr("Stop  %1").arg(win.clock(win.recorder.seconds)) : qsTr("Record")
                onClicked: if (!win.recorder.saving) win.record()
            }
            Button {
                visible: win.recorder.replaying
                large: true
                icon: Icons.replay
                text: win.recorder.savingReplay ? qsTr("Saving…") : win.recorder.replayLength < 60 ? qsTr("Save last %1 s").arg(win.recorder.replayLength) : qsTr("Save last %1 min").arg(win.recorder.replayLength / 60)
                onClicked: win.replay()
            }
            IconButton { id: tuner; anchors.verticalCenter: parent.verticalCenter; visible: win.recorder.works; size: 48; iconSize: 22; checked: win.panel === "sound"; icon: Icons.tune; tip: qsTr("What's heard in recordings"); onClicked: win.show("sound") }
            Button { id: bank; visible: !!Library.states.of(win.gameId, Library.states.revision).works; large: true; icon: Icons.saveBackup; text: qsTr("Save states"); onClicked: win.show("states") }
            Button { id: scribble; large: true; icon: Icons.note; text: qsTr("Notes"); onClicked: win.show("notes") }
            Button { id: trophies; visible: win.hasEarned; large: true; icon: Icons.trophy; text: qsTr("%1 of %2").arg(win.earned.done ?? 0).arg(win.earned.total ?? 0); onClicked: win.show("achievements") }
            Button { id: quit; large: true; icon: Icons.power; text: win.game.state === "stopping" ? qsTr("Force it to close") : qsTr("Close the game"); onClicked: win.show("close") }
        }
        Text { anchors { horizontalCenter: parent.horizontalCenter; top: buttons.bottom; topMargin: 14 } text: win.note; color: Theme.green; font { family: Theme.font; pixelSize: 16 } }

        // Closing it is asked about first
        Rectangle { anchors.fill: parent; visible: win.panel === "close"; color: Theme.tint(Theme.bgDark, 0.6); MouseArea { anchors.fill: parent; onClicked: win.show("close") } }
        Rectangle {
            id: asking
            visible: win.panel === "close"
            anchors.centerIn: parent
            width: 460
            height: question.implicitHeight + 56
            radius: Theme.radiusXL
            color: Theme.surfaceHigh
            border { width: 1; color: Theme.outline }
            MouseArea { anchors.fill: parent }
            Column {
                id: question
                anchors { left: parent.left; right: parent.right; margins: 28; verticalCenter: parent.verticalCenter }
                spacing: 16
                Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: qsTr("Close %1?").arg(win.game.name ?? ""); textFormat: Text.PlainText; color: Theme.text; font { family: Theme.font; pixelSize: Theme.textHeadline } }
                Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: win.game.state === "stopping" ? qsTr("It was asked to close already. Now it's ended at once.") : qsTr("What you haven't saved in it is lost."); color: Theme.textDim; font { family: Theme.font; pixelSize: Theme.textBody } }
                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 10
                    Button { id: stay; text: qsTr("Keep playing"); onClicked: win.show("close") }
                    Button { kind: "danger"; icon: Icons.power; text: qsTr("Close it"); onClicked: { win.closeGame(win.gameId); win.leave() } }
                }
            }
        }
    }
    OnScreenKeyboard { id: osk; size: win.unit * 1.15 }
}
