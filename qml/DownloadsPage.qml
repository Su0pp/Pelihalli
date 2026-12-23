import QtQuick
import QtQuick.Layouts

// Everything being installed or updated, what's unfinished or out of date, and what came last.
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
    readonly property string current: queue[0] ?? ""
    readonly property var job: stores.jobs[current]
    readonly property var game: Library.get(current, Library.revision)
    readonly property var protons: Object.keys(Proton.jobs)
    readonly property var updates: Library.withUpdates(Library.revision).filter(id => !stores.jobs[id])
    readonly property var unfinished: Library.unfinished(Library.revision).filter(id => !stores.jobs[id])

    function reset() { contentY = 0 }
    function toEnd() { contentY = Math.max(0, contentHeight - height) }

    // A game with its cover, something about it, and buttons
    component Line: RowLayout {
        id: line
        property string gameId
        property string about
        property color aboutColor: Theme.textMuted
        readonly property var entry: Library.get(gameId, Library.revision)
        default property alias buttons: slot.data
        Layout.fillWidth: true
        spacing: 14
        Rectangle {
            implicitWidth: 40; implicitHeight: 56
            radius: Theme.radiusSmall
            color: Theme.surfaceHighest
            clip: true
            Image { anchors.fill: parent; source: line.entry.cover ? Theme.art(line.entry.cover, 0) : ""; sourceSize: Qt.size(120, 180); fillMode: Image.PreserveAspectCrop; asynchronous: true }
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            Text { Layout.fillWidth: true; text: line.entry.name ?? ""; color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
            Text { Layout.fillWidth: true; visible: text !== ""; text: line.about; color: line.aboutColor; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textSmall } }
        }
        Row { id: slot; spacing: 8 }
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
        width: Math.min(page.width - Theme.edge - 6, 980)
        spacing: Theme.pad

        Text {
            Layout.topMargin: Theme.edge
            Layout.bottomMargin: 4
            text: qsTr("Downloads")
            color: Theme.text
            font { family: Theme.font; pixelSize: Theme.textHeadline; weight: Font.Medium }
        }

        Card {
            Layout.fillWidth: true
            title: !page.job ? qsTr("Nothing is downloading") : page.game.name ?? ""
            subtitle: !page.job ? qsTr("Games you install from Epic Games and GOG show up here. Steam has its own downloads page.")
                                : ({ install: qsTr("Installing"), update: qsTr("Updating"), repair: qsTr("Checking files"), uninstall: qsTr("Uninstalling") })[page.job.action] + qsTr(", from %1").arg(Theme.sourceName(page.game.source))
            icon: Icons.downloads
            accent: Theme.blue
            lobes: 8; hoverLobes: 10

            Text {
                visible: !!page.job
                Layout.fillWidth: true
                text: page.job ? Theme.jobText(page.job, true) : ""
                color: Theme.textDim
                elide: Text.ElideRight
                font { family: Theme.font; pixelSize: Theme.textBody }
            }
            Bar { visible: !!page.job; value: page.job ? page.job.progress : 0 }
            Row {
                visible: !!page.job
                Layout.alignment: Qt.AlignRight
                spacing: 8
                Button { kind: "text"; text: qsTr("Show the game"); onClicked: page.openGame(page.current) }
                Button { icon: Icons.stop; text: qsTr("Stop"); enabled: !!page.job && page.job.step !== "stopping" && page.job.action !== "uninstall"; onClicked: page.stores.cancel(page.current) }
            }
        }

        Card {
            Layout.fillWidth: true
            visible: page.queue.length > 1
            title: qsTr("Next")
            subtitle: page.queue.length === 2 ? qsTr("1 waiting") : qsTr("%1 waiting").arg(page.queue.length - 1)
            icon: Icons.clock
            accent: Theme.cyan
            lobes: 9; hoverLobes: 7
            Repeater {
                model: Math.max(0, page.queue.length - 1)
                Line {
                    required property int index
                    readonly property string waiting: page.queue[index + 1] ?? ""
                    gameId: waiting
                    about: ({ install: qsTr("Install"), update: qsTr("Update"), repair: qsTr("Check files"), uninstall: qsTr("Uninstall") })[page.stores.jobs[waiting]?.action] ?? ""
                    Button { visible: index > 0; kind: "text"; icon: Icons.up; text: qsTr("Do this next"); onClicked: page.stores.next(waiting) }
                    Button { icon: Icons.close; text: qsTr("Remove"); onClicked: page.stores.cancel(waiting) }
                }
            }
        }

        Card {
            Layout.fillWidth: true
            visible: page.protons.length > 0
            title: qsTr("Proton")
            subtitle: page.protons.length === 1 ? qsTr("1 version") : qsTr("%1 versions").arg(page.protons.length)
            icon: Icons.proton
            accent: Theme.purple
            lobes: 6; hoverLobes: 9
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
        }

        Card {
            Layout.fillWidth: true
            visible: page.updates.length > 0
            title: qsTr("Updates")
            subtitle: page.updates.length === 1 ? qsTr("1 game has a newer version") : qsTr("%1 games have a newer version").arg(page.updates.length)
            icon: Icons.update
            accent: Theme.green
            lobes: 7; hoverLobes: 9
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
            Button { visible: page.updates.length > 1; Layout.alignment: Qt.AlignRight; kind: "filled"; icon: Icons.update; text: qsTr("Update all"); onClicked: page.stores.updateAll() }
        }

        Card {
            Layout.fillWidth: true
            visible: page.unfinished.length > 0
            title: qsTr("Unfinished")
            subtitle: qsTr("Stopped, and ready to go on from there")
            icon: Icons.download
            accent: Theme.yellow
            lobes: 5; hoverLobes: 8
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
        }

        Card {
            Layout.fillWidth: true
            visible: page.stores.history.length > 0
            title: qsTr("Lately")
            subtitle: qsTr("What finished, or didn't")
            icon: Icons.history
            accent: Theme.orange
            lobes: 10; hoverLobes: 7
            Repeater {
                model: Math.min(8, page.stores.history.length)
                Line {
                    required property int index
                    readonly property var past: page.stores.history[index] ?? ({})
                    gameId: past.id ?? ""
                    about: (past.error ? past.error : ({ install: qsTr("Installed"), update: qsTr("Updated"), repair: qsTr("Files checked") })[past.action] ?? "") + "  ·  " + Theme.moment(past.when)
                    aboutColor: past.error ? Theme.yellow : Theme.textMuted
                    Button { kind: "text"; text: qsTr("Show"); onClicked: page.openGame(past.id) }
                }
            }
            Button { Layout.alignment: Qt.AlignRight; kind: "text"; icon: Icons.close; text: qsTr("Clear the list"); onClicked: page.stores.clearHistory() }
        }
    }
}
