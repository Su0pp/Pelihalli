import QtQuick
import QtQuick.Layouts

// Proton versions: the default one, what's installed, and more to download.
Flickable {
    id: page
    contentHeight: col.implicitHeight + Theme.edge + 72
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    WheelScroll { flickable: page }
    signal removeBuild(var build)

    function reset() { contentY = 0 }
    function toEnd() { contentY = Math.max(0, contentHeight - height) }
    function look() { Proton.scan(); for (const s of Proton.sources) Proton.fetch(s.key) }
    onVisibleChanged: if (visible) look()

    // One line of a list: a name, something about it, and a button
    component Line: RowLayout {
        id: line
        property string name
        property string about
        property var job // set while it's being downloaded
        property string action
        property string actionIcon
        property bool actionEnabled: true
        signal clicked()
        Layout.fillWidth: true
        spacing: 14
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            Text {
                Layout.fillWidth: true
                text: line.name
                color: Theme.text
                elide: Text.ElideMiddle
                font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium }
            }
            Text {
                Layout.fillWidth: true
                visible: text !== ""
                text: !line.job ? line.about
                    : line.job.step === "waiting" ? qsTr("Waiting for the other download")
                    : line.job.step === "checking" ? qsTr("Checking…")
                    : line.job.step === "unpacking" ? qsTr("Unpacking…") : qsTr("Downloading, %1 %").arg(Math.floor(line.job.progress * 100))
                color: Theme.textMuted
                elide: Text.ElideRight
                font { family: Theme.font; pixelSize: Theme.textSmall }
            }
            Rectangle {
                visible: !!line.job
                Layout.fillWidth: true
                Layout.topMargin: 3
                implicitHeight: 6
                radius: 3
                color: Theme.surfaceHighest
                Rectangle {
                    width: parent.width * (line.job ? line.job.progress : 0)
                    height: parent.height
                    radius: 3
                    color: Theme.blue
                    Behavior on width { NumberAnimation { duration: Theme.medium } }
                }
            }
        }
        Button {
            visible: line.action !== ""
            kind: line.job ? "text" : "tonal"
            text: line.action
            icon: line.actionIcon
            enabled: line.actionEnabled
            onClicked: line.clicked()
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
            text: qsTr("Proton")
            color: Theme.text
            font { family: Theme.font; pixelSize: Theme.textHeadline; weight: Font.Medium }
        }

        Card {
            Layout.fillWidth: true
            title: qsTr("Your versions")
            subtitle: Proton.installed.length === 1 ? qsTr("1 installed") : qsTr("%1 installed").arg(Proton.installed.length)
            icon: Icons.proton
            accent: Theme.blue
            lobes: 8; hoverLobes: 10

            SettingRow {
                title: qsTr("Default for Windows games")
                description: Library.umuFound ? qsTr("For your own games. Each one can also choose for itself. The newest versions are fetched by umu-launcher when a game starts.")
                                              : qsTr("Windows games you add yourself run through umu-launcher, which isn't installed.")
                ProtonPicker { value: Settings.defaultProton; onPicked: v => Settings.defaultProton = v }
            }
            // By number, so that a button keeps the focus while the list changes under it
            Repeater {
                model: Proton.installed.length
                Line {
                    required property int index
                    readonly property var build: Proton.installed[index] ?? ({})
                    readonly property int uses: Library.usesOf(build.path ?? "", Library.revision)
                    name: build.name ?? ""
                    about: [build.source === "valve" ? qsTr("From Steam") : build.removable ? "" : qsTr("Installed by the system"),
                            Settings.defaultProton === build.path ? qsTr("Default") : "",
                            uses === 1 ? qsTr("Used by 1 game") : uses > 1 ? qsTr("Used by %1 games").arg(uses) : ""].filter(t => t).join("  ·  ") || qsTr("Not chosen for any game")
                    action: build.removable ? qsTr("Remove") : ""
                    actionIcon: Icons.trash
                    onClicked: page.removeBuild(build)
                }
            }
            SettingRow {
                title: qsTr("In Steam")
                description: qsTr("Downloads go where Steam looks for them. Restart Steam, then choose one under a game's Properties, Compatibility.")
                Button { icon: Icons.folder; text: qsTr("Open folder"); onClicked: Proton.openFolder() }
            }
        }

        Card {
            Layout.fillWidth: true
            title: qsTr("Proton")
            subtitle: qsTr("Valve's own")
            icon: Icons.steam
            accent: Theme.cyan
            lobes: 9; hoverLobes: 7

            Text {
                Layout.fillWidth: true
                text: qsTr("The one Steam uses by default. Valve only offers it through Steam, which also keeps it up to date.")
                color: Theme.textMuted
                wrapMode: Text.Wrap
                font { family: Theme.font; pixelSize: Theme.textSmall }
            }
            Repeater {
                model: Proton.valve.length
                Line {
                    required property int index
                    readonly property var app: Proton.valve[index] ?? ({})
                    name: app.name ?? ""
                    action: app.installed ? qsTr("Installed") : qsTr("Install in Steam")
                    actionIcon: app.installed ? Icons.check : Icons.download
                    actionEnabled: !app.installed
                    onClicked: Proton.installValve(app.appId)
                }
            }
        }

        Repeater {
            model: Proton.sources
            Card {
                id: source
                required property var modelData
                required property int index
                readonly property var listing: Proton.releases[modelData.key] ?? ({ state: "", list: [] })
                property int shown: 4
                Layout.fillWidth: true
                title: modelData.title
                subtitle: listing.state === "loading" ? qsTr("Looking for versions…")
                        : listing.state === "failed" ? qsTr("The list couldn't be loaded")
                        : listing.list.length ? qsTr("Newest: %1").arg(listing.list[0].tag) : ""
                icon: Icons.box
                accent: [Theme.purple, Theme.orange, Theme.green][index % 3]
                lobes: 6 + index; hoverLobes: 9

                Text {
                    Layout.fillWidth: true
                    text: source.modelData.about
                    color: Theme.textMuted
                    wrapMode: Text.Wrap
                    font { family: Theme.font; pixelSize: Theme.textSmall }
                }
                Repeater {
                    model: Math.min(source.shown, source.listing.list.length)
                    Line {
                        required property int index
                        readonly property var release: source.listing.list[index] ?? ({})
                        name: release.tag ?? ""
                        about: [release.date, release.size > 0 ? Qt.locale().formattedDataSize(release.size) : "", release.preview ? qsTr("Preview") : ""].filter(t => t).join("  ·  ")
                        job: Proton.jobs[release.tag]
                        action: job ? qsTr("Cancel") : release.installed ? qsTr("Installed") : qsTr("Download")
                        actionIcon: job ? Icons.close : release.installed ? Icons.check : Icons.download
                        actionEnabled: !!job || !release.installed
                        onClicked: job ? Proton.cancel(release.tag) : Proton.install(source.modelData.key, release.tag)
                    }
                }
                Row {
                    spacing: 8
                    Button {
                        visible: source.listing.list.length > source.shown
                        kind: "text"
                        icon: Icons.chevronDown
                        text: qsTr("Older versions")
                        onClicked: source.shown += 8
                    }
                    Button {
                        visible: source.listing.state === "failed" || source.listing.state === "ready"
                        kind: "text"
                        icon: Icons.refresh
                        text: source.listing.state === "failed" ? qsTr("Try again") : qsTr("Check for new")
                        onClicked: Proton.fetch(source.modelData.key, true)
                    }
                    Button { kind: "text"; icon: Icons.open; text: qsTr("Website"); onClicked: Qt.openUrlExternally(source.modelData.web) }
                }
            }
        }
    }
}
