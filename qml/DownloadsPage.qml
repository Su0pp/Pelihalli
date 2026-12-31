import QtQuick
import QtQuick.Layouts

// What's being downloaded on top with its numbers, then what comes next, and what has finished.
Flickable {
    id: page
    contentHeight: col.implicitHeight + Theme.edge + 72
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    WheelScroll { flickable: page }
    signal openGame(string id)
    signal discard(string id)

    readonly property var stores: Library.stores
    readonly property var queue: stores.queue
    readonly property var pace: Library.pace
    // What's holding downloads up or slowing them down
    readonly property string pacing: {
        const name = pace.game !== "" ? Library.get(pace.game, 0).name ?? "" : ""
        if (pace.held === "paused") return qsTr("Paused")
        if (pace.held === "playing") return qsTr("Paused while you play %1").arg(name)
        if (pace.held === "hours") return qsTr("Waiting until %1").arg(Theme.hourText(new Date(pace.begins * 1000).getHours()))
        if (pace.slowed) return qsTr("At most %1/s while you play %2").arg(size(pace.limit)).arg(name)
        return ""
    }
    onVisibleChanged: if (visible) pace.look()
    Component.onCompleted: pace.look()
    readonly property string current: queue[0] ?? ""
    readonly property var job: stores.jobs[current]
    readonly property var game: Library.get(current, Library.revision)
    readonly property var protons: Object.keys(Proton.jobs)
    readonly property var updates: Library.withUpdates(Library.revision).filter(id => !stores.jobs[id])
    readonly property var modded: Library.mods.updates(Library.mods.revision)
    readonly property var unfinished: Library.unfinished(Library.revision).filter(id => !stores.jobs[id])

    readonly property string about: !job ? "" : ({ install: qsTr("Installing"), update: qsTr("Updating"), repair: Theme.isDirect(game.source) ? qsTr("Downloading again") : qsTr("Checking files"), uninstall: qsTr("Uninstalling"), "import": qsTr("Looking at the files") })[job.action] + qsTr(", from %1").arg(Theme.sourceName(game.source))

    function size(bytes) { return Qt.locale().formattedDataSize(bytes, 1) }
    function speed(bytes) { return bytes > 0 ? qsTr("%1/s").arg(size(bytes)) : "–" }
    function reset() { contentY = 0 }
    function toEnd() { contentY = Math.max(0, contentHeight - height) }

    // A game with its cover, something about it, and buttons
    component Line: Rectangle {
        id: line
        property string gameId
        property string about
        property color aboutColor: Theme.textMuted
        readonly property var entry: Library.get(gameId, Library.revision)
        default property alias buttons: slot.data
        Layout.fillWidth: true
        implicitHeight: 80
        radius: Theme.radiusLarge
        color: Theme.surface
        RowLayout {
        anchors { fill: parent; leftMargin: 12; rightMargin: 16 }
        spacing: 14
        Rectangle {
            implicitWidth: 40; implicitHeight: 56
            radius: Theme.radiusSmall
            color: Theme.surfaceHighest
            clip: true
            Image { anchors.fill: parent; source: line.entry.cover ? Theme.art(line.entry.cover, 0) : ""; sourceSize: Qt.size(160, 240); fillMode: Image.PreserveAspectCrop; asynchronous: true }
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            Text { Layout.fillWidth: true; text: line.entry.name ?? ""; color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
            Text { Layout.fillWidth: true; visible: text !== ""; text: line.about; color: line.aboutColor; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textSmall } }
        }
        Row { id: slot; spacing: 8 }
        }
    }
    // Like "Up next (2) ————— [Update all]"
    component Heading: RowLayout {
        id: heading
        property string text
        property int count
        default property alias buttons: extra.data
        Layout.fillWidth: true
        Layout.topMargin: Theme.gap
        Layout.minimumHeight: 40
        spacing: 12
        Text { text: heading.text; color: Theme.text; font { family: Theme.font; pixelSize: Theme.textTitle; weight: Font.Medium } }
        Text { text: heading.count; color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textTitle } }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.outlineDim }
        RowLayout { id: extra; Layout.fillWidth: false; spacing: 8 }
    }
    component Stat: Column {
        id: stat
        property string icon
        property string label
        property real speed
        property color accent
        spacing: 4
        Row {
            spacing: 6
            Icon { anchors.verticalCenter: parent.verticalCenter; path: stat.icon; size: 16; color: stat.accent }
            Text { text: stat.label; color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall; weight: Font.Medium } }
        }
        Text { text: page.speed(stat.speed); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textTitle + 2; weight: Font.Medium } }
    }
    component Bar: Rectangle {
        property real value
        Layout.fillWidth: true
        implicitHeight: 8
        radius: 4
        color: Theme.surfaceHighest
        Rectangle {
            width: Math.max(height, parent.width * parent.value)
            height: parent.height; radius: 4
            color: Theme.blue
            Behavior on width { NumberAnimation { duration: Theme.medium } }
        }
    }

    ColumnLayout {
        id: col
        x: 6
        y: 6
        width: page.width - Theme.edge - 6
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: Theme.edge
            Layout.bottomMargin: 4
            spacing: 8
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text { Layout.fillWidth: true; elide: Text.ElideRight; text: qsTr("Downloads"); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textHeadline; weight: Font.Medium } }
                Text {
                    Layout.fillWidth: true
                    visible: text !== ""
                    text: page.pacing
                    color: page.pace.held !== "" ? Theme.yellow : Theme.textMuted
                    elide: Text.ElideRight
                    font { family: Theme.font; pixelSize: Theme.textSmall }
                }
            }
            Picker {
                options: [{ label: qsTr("No speed limit"), value: 0 }].concat(Theme.speeds)
                current: Settings.downloadLimit
                onPicked: v => { Settings.downloadLimit = v; page.pace.look() }
            }
            Button {
                icon: page.pace.held !== "" ? Icons.play : Icons.pause
                kind: page.pace.held !== "" ? "filled" : "tonal"
                text: page.pace.held === "" ? qsTr("Pause") : page.pace.held === "paused" ? qsTr("Go on") : qsTr("Go on anyway")
                onClicked: page.pace.held !== "" ? page.pace.goOn() : page.pace.pause()
            }
        }

        // What's being downloaded
        Rectangle {
            id: now
            visible: !!page.job
            Layout.fillWidth: true
            implicitHeight: 268
            radius: Theme.radiusXL
            readonly property color accent: Theme.nameColor(page.game.name ?? "")
            color: Qt.tint(Theme.surface, Theme.tint(accent, 0.10))

            Picture {
                id: hero
                anchors.fill: parent
                path: page.game.hero ?? ""
                corner: Theme.radiusXL
                dots: Screen.devicePixelRatio * Theme.zoom
                fillMode: Image.PreserveAspectCrop
            }
            Rectangle { // the numbers are on the right, the picture shows on the left
                anchors.fill: parent
                radius: parent.radius
                visible: hero.ready
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: Theme.tint(Theme.surface, 0.25) }
                    GradientStop { position: 0.35; color: Theme.tint(Theme.surface, 0.55) }
                    GradientStop { position: 0.62; color: Theme.tint(Theme.surface, 0.97) }
                    GradientStop { position: 1; color: Theme.surface }
                }
            }
            Rectangle { // and the bar at the bottom
                anchors.fill: parent
                radius: parent.radius
                visible: hero.ready
                gradient: Gradient {
                    GradientStop { position: 0.35; color: Theme.tint(Theme.surface, 0) }
                    GradientStop { position: 0.72; color: Theme.tint(Theme.surface, 0.92) }
                    GradientStop { position: 1; color: Theme.surface }
                }
            }
            Rectangle { anchors.fill: parent; radius: parent.radius; color: "transparent"; border { width: 1; color: Theme.outlineDim } }

            Image {
                id: logo
                anchors { left: parent.left; top: parent.top; margins: 28 }
                width: Math.min(300, parent.width * 0.32); height: 100
                source: Theme.file(page.game.logo)
                sourceSize.width: 300 * Screen.devicePixelRatio * Theme.zoom
                fillMode: Image.PreserveAspectFit
                horizontalAlignment: Image.AlignLeft
                asynchronous: true
                visible: status === Image.Ready
            }
            Text {
                anchors { left: parent.left; top: parent.top; margins: 28 }
                width: parent.width - stats.width - 84
                visible: !logo.visible
                text: page.game.name ?? ""
                color: Theme.text
                elide: Text.ElideRight
                maximumLineCount: 2
                wrapMode: Text.Wrap
                font { family: Theme.font; pixelSize: Theme.textHeadline; weight: Font.Medium }
            }
            Row {
                id: stats
                anchors { right: parent.right; top: parent.top; margins: 28 }
                spacing: 28
                Stat { icon: Icons.download; label: qsTr("Network"); speed: page.job?.speed ?? 0; accent: Theme.blue }
                Stat { icon: Icons.up; label: qsTr("Peak"); speed: page.job?.peak ?? 0; accent: Theme.cyan }
                Stat { icon: Icons.disk; label: qsTr("Disk usage"); speed: page.job?.disk ?? 0; accent: Theme.green }
            }

            ColumnLayout {
                anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 28; bottomMargin: 24 }
                spacing: 10
                RowLayout {
                    spacing: 8
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            Layout.fillWidth: true
                            text: !page.job ? "" : logo.visible ? page.game.name + "  ·  " + page.about : page.about
                            color: Theme.textMuted
                            elide: Text.ElideRight
                            font { family: Theme.font; pixelSize: Theme.textSmall }
                        }
                        Text {
                            Layout.fillWidth: true
                            text: page.job ? Theme.jobText(page.job, false) : ""
                            color: Theme.text
                            elide: Text.ElideRight
                            font { family: Theme.font; pixelSize: Theme.textTitle; weight: Font.Medium }
                        }
                    }
                    Button { kind: "text"; text: qsTr("Show"); onClicked: page.openGame(page.current) }
                    Button { icon: Icons.stop; text: qsTr("Stop"); enabled: !!page.job && page.job.step !== "stopping" && page.job.step !== "pausing" && page.job.action !== "uninstall"; onClicked: page.stores.cancel(page.current) }
                }
                Bar { value: page.job ? page.job.progress : 0 }
                RowLayout {
                    Text {
                        Layout.fillWidth: true
                        text: !page.job || page.job.done <= 0 ? "" : page.job.total > 0 ? qsTr("%1 of %2").arg(page.size(Math.min(page.job.done, page.job.total))).arg(page.size(page.job.total)) : qsTr("%1 downloaded").arg(page.size(page.job.done))
                        color: Theme.textDim
                        font { family: Theme.font; pixelSize: Theme.textSmall }
                    }
                    Text { text: page.job && page.job.step === "downloading" ? Theme.timeLeft(page.job.left) : ""; color: Theme.textDim; font { family: Theme.font; pixelSize: Theme.textSmall } }
                }
            }
        }
        Card {
            visible: !page.job
            Layout.fillWidth: true
            title: qsTr("Nothing is downloading")
            subtitle: qsTr("Games you install from Epic Games, GOG, itch.io and Humble Bundle show up here. Steam has its own downloads page.")
            icon: Icons.downloads
            accent: Theme.blue
            lobes: 8; hoverLobes: 10
        }

        Heading { text: qsTr("Up next"); count: Math.max(0, page.queue.length - 1) }
        Text {
            visible: page.queue.length < 2
            text: qsTr("Nothing is waiting")
            color: Theme.textMuted
            font { family: Theme.font; pixelSize: Theme.textBody }
        }
        Repeater {
            model: Math.max(0, page.queue.length - 1)
            Line {
                required property int index
                readonly property string waiting: page.queue[index + 1] ?? ""
                gameId: waiting
                about: ({ install: qsTr("Install"), update: qsTr("Update"), repair: qsTr("Check files"), uninstall: qsTr("Uninstall"), "import": qsTr("Look at the files") })[page.stores.jobs[waiting]?.action] ?? ""
                Button { visible: index > 0; kind: "text"; icon: Icons.up; text: qsTr("Do this next"); onClicked: page.stores.next(waiting) }
                Button { icon: Icons.close; text: qsTr("Remove"); onClicked: page.stores.cancel(waiting) }
            }
        }

        Heading { visible: page.unfinished.length > 0; text: qsTr("Unfinished"); count: page.unfinished.length }
        Repeater {
            model: page.unfinished.length
            Line {
                required property int index
                readonly property string id: page.unfinished[index] ?? ""
                gameId: id
                about: entry.path ?? ""
                Button { kind: "text"; icon: Icons.trash; text: qsTr("Delete"); onClicked: page.discard(id) }
                Button { icon: Icons.download; text: qsTr("Continue"); onClicked: page.stores.resume(id) }
            }
        }

        Heading {
            visible: page.updates.length > 0
            text: qsTr("Updates")
            count: page.updates.length
            Button { visible: page.updates.length > 1; icon: Icons.update; text: qsTr("Update all"); onClicked: page.stores.updateAll() }
        }
        Repeater {
            model: page.updates.length
            Line {
                required property int index
                readonly property string id: page.updates[index] ?? ""
                gameId: id
                about: entry.state ? qsTr("Close the game to update it") : Theme.sourceName(entry.source)
                Button { icon: Icons.update; text: qsTr("Update"); enabled: !entry.state; onClicked: page.stores.update(id) }
            }
        }

        Heading {
            visible: page.modded.length > 0
            text: qsTr("Mods")
            count: page.modded.reduce((sum, g) => sum + g.count, 0)
            Button { visible: page.modded.length > 1; icon: Icons.update; text: qsTr("Update all"); onClicked: Library.mods.updateAll() }
        }
        Repeater {
            model: page.modded.length
            Line {
                required property int index
                readonly property var one: page.modded[index] ?? ({ id: "", names: [], working: false })
                gameId: one.id
                about: one.working ? qsTr("Updating…") : entry.state ? qsTr("Close the game to update its mods") : one.names.join(", ")
                Button { icon: Icons.update; text: qsTr("Update"); opacity: one.working || entry.state ? 0.38 : 1; onClicked: if (!one.working && !entry.state) Library.mods.updateAll(one.id) }
            }
        }

        Heading { visible: page.protons.length > 0; text: qsTr("Proton"); count: page.protons.length }
        Repeater {
            model: page.protons.length
            ColumnLayout {
                id: proton
                required property int index
                readonly property string tag: page.protons[index] ?? ""
                readonly property var job: Proton.jobs[tag]
                Layout.fillWidth: true
                spacing: 6
                RowLayout {
                    spacing: 14
                    Text { Layout.fillWidth: true; text: proton.tag; color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                    Text {
                        text: !proton.job ? "" : proton.job.step === "waiting" ? qsTr("Waiting") : proton.job.step === "checking" ? qsTr("Checking…")
                            : proton.job.step === "unpacking" ? qsTr("Unpacking…") : qsTr("%1 %").arg(Math.floor(proton.job.progress * 100))
                        color: Theme.textMuted
                        font { family: Theme.font; pixelSize: Theme.textSmall }
                    }
                    Button { kind: "text"; icon: Icons.close; text: qsTr("Cancel"); onClicked: Proton.cancel(proton.tag) }
                }
                Bar { value: proton.job ? proton.job.progress : 0 }
            }
        }

        Heading {
            visible: page.stores.history.length > 0
            text: qsTr("Completed")
            count: page.stores.history.length
            Button { kind: "text"; icon: Icons.close; text: qsTr("Clear all"); onClicked: page.stores.clearHistory() }
        }
        Repeater {
            model: page.stores.history.length
            Line {
                required property int index
                readonly property var past: page.stores.history[index] ?? ({})
                gameId: past.id ?? ""
                about: [past.error ? past.error : ({ install: qsTr("Installed"), update: qsTr("Updated"), repair: qsTr("Files checked"), "import": qsTr("Added") })[past.action] ?? "",
                        past.size > 0 ? qsTr("%1 downloaded").arg(page.size(past.size)) : "", Theme.moment(past.when)].filter(t => t).join("  ·  ")
                aboutColor: past.error ? Theme.yellow : Theme.textMuted
                Button { text: qsTr("Show"); onClicked: page.openGame(past.id) }
                IconButton { icon: Icons.close; tip: qsTr("Remove"); onClicked: page.stores.forget(past.id) }
            }
        }
    }
}
