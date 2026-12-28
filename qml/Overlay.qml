import QtQuick
import QtQuick.Window

// What opens over a game: the time, how long it has been on, the controller's battery, what's playing,
// how loud it is, its achievements, notes about it, a screenshot, a recording, and closing it.
Window {
    id: win
    property string gameId: ""
    property bool open: false     // also while it steps aside for a screenshot
    property string panel: ""     // "", "achievements", "notes", "sound" or "close"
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
        else if (panel === "notes") pad.forceActiveFocus(Qt.TabFocusReason)
        else if (panel === "sound") Nav.first(sounds)
        else if (panel === "close") stay.forceActiveFocus(Qt.TabFocusReason)
        else (p === "close" ? quit : p === "notes" ? scribble : p === "sound" ? tuner : trophies).forceActiveFocus(Qt.TabFocusReason)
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
            Row {
                anchors.right: parent.right
                spacing: 6
                visible: Input.padBattery >= 0
                Icon { anchors.verticalCenter: parent.verticalCenter; size: 22; path: Input.padCharging ? Icons.batteryCharging : Input.padBattery <= 25 ? Icons.batteryLow : Input.padBattery >= 90 ? Icons.batteryFull : Icons.battery; color: Input.padBattery <= 25 && !Input.padCharging ? Theme.orange : Theme.textDim }
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Controller %1 %").arg(Input.padBattery); color: Theme.textDim; font { family: Theme.font; pixelSize: 18 } }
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
            Text { id: about; anchors { left: parent.left; top: parent.top; margins: 24 } text: qsTr("Notes"); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textTitle; weight: Font.Medium } }
            GameNote { id: pad; textSize: 17; gameId: win.gameId; navigable: visible; anchors { left: parent.left; right: parent.right; top: about.bottom; bottom: parent.bottom; margins: 24; topMargin: 16 } }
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
