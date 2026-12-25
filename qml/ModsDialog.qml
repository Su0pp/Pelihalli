import QtQuick
import QtQuick.Window

// A game's mods: the ones it has, and the sites to get more from.
Dialog {
    id: root
    property string gameId
    property var picker // Main's FilePicker
    property string tab: "installed"
    property bool finding: false // looking for the game on a site
    property string sure         // the mod whose bin was pressed once
    readonly property var mods: Library.mods
    readonly property int rev: mods.revision
    readonly property var now: opened || visible ? mods.state(gameId, rev) : ({})
    readonly property var list: now.mods ?? []
    readonly property var workshop: now.workshop ?? []
    readonly property string steam: now.steam ?? ""
    readonly property bool busy: !!now.step
    readonly property var question: now.question ?? null
    readonly property bool site: tab !== "installed" && tab !== "workshop"
    readonly property var place: site && (opened || visible) ? mods.site(gameId, tab, rev) : ({})
    readonly property var found: site && (opened || visible) ? mods.results(gameId, tab, rev) : ({})
    readonly property var items: found.items ?? []
    readonly property bool browsing: site && !question && !finding && place.state === "ready"
    readonly property bool asking: site && !question && (finding || place.state === "none") && tab !== "thunderstore"
    readonly property string siteName: ({ thunderstore: "Thunderstore", gamebanana: "GameBanana", modio: "mod.io" })[tab] ?? ""
    signal settings()

    width: 880
    title: qsTr("Mods for %1").arg(Library.get(gameId).name ?? "")

    function show(id) {
        gameId = id; tab = "installed"; finding = false; sure = ""; words.text = ""; other.text = ""
        mods.open(id)
        scroller.contentY = 0
        open()
    }
    function look(more) { mods.browse(gameId, tab, words.text, order.current, !!more); if (!more) scroller.contentY = 0 }
    function go(where) {
        tab = where; finding = false; sure = ""; words.text = ""; other.text = Library.get(gameId).name ?? ""; scroller.contentY = 0
        if (site) { mods.findSite(gameId, where); if (place.state === "ready" && !items.length) look() }
    }
    // Something that had the focus went away. (Nothing is disabled while a mod is installed, as
    // that would lose it too: the library says to wait.)
    function settle() { if (opened && !(tabs.Window.window?.activeFocusItem?.navigable)) Nav.first(contentItem) }
    onPlaceChanged: Qt.callLater(first)
    function first() { if (opened && browsing && !found.state) look() }
    onQuestionChanged: Qt.callLater(() => { if (root.question) answers.itemAt(0)?.forceActiveFocus(Qt.TabFocusReason); else root.settle() })
    // An answer that nobody can give any more shouldn't keep the game waiting
    onClosed: if (question) mods.cancel(gameId)

    component Line: Text { width: parent.width; color: Theme.textMuted; wrapMode: Text.Wrap; font { family: Theme.font; pixelSize: Theme.textBody } }

    // One mod, here or on a site
    component Entry: Rectangle {
        id: entry
        property string picture
        property string name
        property string about
        property string more
        property bool dim: false
        property bool plain: false // without a picture
        property bool pressable: false
        property bool navigable: pressable
        default property alias extras: side.data
        readonly property bool current: activeFocus && Input.device !== "mouse"
        signal pressed()
        activeFocusOnTab: pressable
        width: parent?.width ?? 0
        height: 64
        radius: Theme.radiusMedium
        color: current ? Theme.primaryContainer : ma.containsMouse && pressable ? Theme.surfaceHighest : "transparent"
        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) entry.pressed() }
        Keys.onEnterPressed: entry.pressed()
        // There's nothing further left in a row, so it shouldn't jump up to what's left of it there
        Keys.onLeftPressed: event => {
            for (const b of side.children) if (b.visible && b.navigable) { event.accepted = b.activeFocus; return }
            event.accepted = false
        }
        MouseArea { id: ma; anchors.fill: parent; enabled: entry.pressable; hoverEnabled: Input.device === "mouse"; cursorShape: Qt.PointingHandCursor; onClicked: entry.pressed() }
        NetImage { id: art; anchors { left: parent.left; leftMargin: 10; verticalCenter: parent.verticalCenter } width: 48; height: 48; visible: !entry.plain; radius: Theme.radiusSmall; source: entry.picture; opacity: entry.dim ? 0.5 : 1 }
        Column {
            anchors { left: entry.plain ? parent.left : art.right; leftMargin: entry.plain ? 16 : 14; right: side.left; rightMargin: 14; verticalCenter: parent.verticalCenter }
            opacity: entry.dim ? 0.6 : 1
            spacing: 2
            Row {
                width: parent.width
                spacing: 8
                Text { width: Math.min(implicitWidth, parent.width - (by.visible ? by.width + 8 : 0)); text: entry.name; textFormat: Text.PlainText; color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                Text { id: by; anchors.baseline: parent.children[0].baseline; visible: text !== ""; width: Math.min(implicitWidth, 280); text: entry.more; textFormat: Text.PlainText; color: Theme.textMuted; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textSmall } }
            }
            Text { width: parent.width; visible: text !== ""; text: entry.about; textFormat: Text.PlainText; color: Theme.textMuted; elide: Text.ElideRight; maximumLineCount: 1; font { family: Theme.font; pixelSize: Theme.textSmall } }
        }
        Row {
            id: side
            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
            spacing: 6
        }
    }

    Segmented {
        id: tabs
        enabled: !root.question
        options: [{ label: root.list.length ? qsTr("Installed (%1)").arg(root.list.length) : qsTr("Installed"), value: "installed" }, { label: "Thunderstore", value: "thunderstore" },
            { label: "GameBanana", value: "gamebanana" }, { label: "mod.io", value: "modio" }]
            .concat(root.steam ? [{ label: "Workshop", value: "workshop" }] : [])
        current: root.tab
        onPicked: v => root.go(v)
    }

    // ---- What's above the list

    Row {
        width: parent.width
        spacing: 12
        visible: root.tab === "installed" && root.list.length > 0 && !root.question
        Column {
            width: parent.width - all.width - (updates.visible ? updates.width + 12 : 0) - folder.width - 24
            anchors.verticalCenter: parent.verticalCenter
            Text { text: qsTr("Play with mods"); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
            Text { width: parent.width; elide: Text.ElideRight; text: root.now.on ? qsTr("Turn this off to play the game as it came.") : qsTr("They're all out of the game's folder now."); color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
        }
        Button { id: updates; anchors.verticalCenter: parent.verticalCenter; visible: (root.now.updates ?? 0) > 0; kind: "filled"; icon: Icons.update; text: qsTr("Update %1").arg(root.now.updates ?? 0); onClicked: root.mods.update(root.gameId, "") }
        IconButton { id: folder; anchors.verticalCenter: parent.verticalCenter; icon: Icons.folder; tip: qsTr("Open the game's folder"); onClicked: root.mods.openFolder(root.gameId) }
        Switch { id: all; anchors.verticalCenter: parent.verticalCenter; checked: !!root.now.on; onToggled: root.mods.setAllOn(root.gameId, !root.now.on) }
    }
    Row {
        width: parent.width
        spacing: 12
        visible: root.browsing
        TextEntry { id: words; width: parent.width - (order.visible ? order.width + 12 : 0) - (change.visible ? change.width + 12 : 0); implicitHeight: 40; pill: true; icon: Icons.search; placeholder: qsTr("Search %1").arg(root.siteName); onAccepted: root.look(); onEdited: if (text === "") root.look() }
        // Its search has an order of its own
        Segmented {
            id: order
            property string choice: "popular"
            visible: root.tab !== "gamebanana" || words.text === ""
            options: [{ label: qsTr("Popular"), value: "popular" }, { label: qsTr("Updated"), value: "updated" }, { label: qsTr("New"), value: "new" }]
            current: choice
            onPicked: v => { choice = v; root.look() }
        }
        IconButton { id: change; visible: root.tab !== "thunderstore"; icon: Icons.pencil; tip: qsTr("Mods for %1. Choose another game…").arg(root.place.name ?? ""); onClicked: { root.finding = true; other.text = Library.get(root.gameId).name ?? ""; root.mods.findSite(root.gameId, root.tab, other.text); Qt.callLater(() => other.forceActiveFocus(Qt.TabFocusReason)) } }
    }
    TextEntry { id: other; visible: root.asking; width: parent.width; icon: Icons.search; placeholder: qsTr("The game's name on %1").arg(root.siteName); onAccepted: { root.finding = true; root.mods.findSite(root.gameId, root.tab, text) } }

    // ---- The list

    Flickable {
        id: scroller
        width: parent.width
        // The window stays the same size, whatever is above and below
        height: Math.max(160, Math.min(540, root.maxHeight - 340)) + (root.browsing || (root.tab === "installed" && root.list.length && !root.question) ? 0 : root.asking ? 8 : 56) - (hint.visible ? hint.height + 16 : 0)
        contentHeight: rows.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        WheelScroll { flickable: scroller }
        Column {
            id: rows
            width: parent.width
            spacing: 4

            // A question about the mod that's being installed
            Text {
                width: parent.width
                visible: !!root.question
                bottomPadding: 8
                text: root.question?.kind === "place" ? qsTr("Where in the game's folder does “%1” go? Its page usually says.").arg(root.question.title) : qsTr("“%1” has several files. Which one?").arg(root.question?.title ?? "")
                textFormat: Text.PlainText
                color: Theme.text
                wrapMode: Text.Wrap
                font { family: Theme.font; pixelSize: Theme.textTitle }
            }
            Repeater {
                id: answers
                model: root.question?.options.length ?? 0
                Entry {
                    required property int index
                    readonly property var option: root.question?.options[index] ?? ({ label: "", about: "" })
                    pressable: true
                    plain: true
                    name: option.label
                    about: option.about
                    onPressed: root.mods.answer(root.gameId, index)
                }
            }
            Button {
                visible: root.question?.kind === "place"
                kind: "text"; icon: Icons.folder; text: qsTr("Another folder…")
                onClicked: root.picker.pickFolder(qsTr("Where the mod's files go"), root.now.folder ?? "", p => root.mods.answerFolder(root.gameId, p))
            }

            // The ones that are here
            Repeater {
                model: root.tab === "installed" && !root.question ? root.list.length : 0
                onCountChanged: Qt.callLater(root.settle)
                Entry {
                    id: own
                    required property int index
                    readonly property var mod: root.list[index] ?? ({ key: "", name: "", neededBy: [] })
                    readonly property bool leaving: root.sure === mod.key
                    picture: mod.icon ?? ""
                    name: mod.name
                    more: mod.version ?? ""
                    dim: !mod.on || !root.now.on
                    about: leaving && mod.neededBy.length ? qsTr("Needed by %1. Press again to remove it.").arg(mod.neededBy.join(", "))
                         : leaving ? qsTr("Press again to remove it.")
                         : [mod.by, mod.automatic && mod.neededBy.length ? qsTr("needed by %1").arg(mod.neededBy.join(", ")) : "", mod.to ? qsTr("in %1").arg(mod.to) : ""].filter(t => t).join("  ·  ")
                    IconButton { visible: !!own.mod.update; icon: Icons.update; ink: Theme.blue; tip: qsTr("Update"); onClicked: root.mods.update(root.gameId, own.mod.key) }
                    IconButton { visible: !!own.mod.page; icon: Icons.open; tip: qsTr("Its page"); onClicked: Qt.openUrlExternally(own.mod.page) }
                    IconButton { icon: Icons.trash; ink: own.leaving ? Theme.red : Theme.textDim; tip: qsTr("Remove"); onClicked: if (own.leaving) { root.sure = ""; root.mods.remove(root.gameId, own.mod.key) } else root.sure = own.mod.key }
                    Item { width: 4; height: 1 }
                    Switch { anchors.verticalCenter: parent.verticalCenter; enabled: !!root.now.on; checked: !!own.mod.on; onToggled: root.mods.setOn(root.gameId, own.mod.key, !own.mod.on) }
                }
            }
            Line {
                visible: root.tab === "installed" && !root.question && !root.list.length
                topPadding: 40
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("No mods yet. The sites above have some for many games.")
            }

            // Mods of a site
            Repeater {
                model: root.browsing ? root.items.length : 0
                onCountChanged: Qt.callLater(root.settle)
                Entry {
                    id: entry
                    required property int index
                    readonly property var mod: root.items[index] ?? ({ key: "", name: "" })
                    picture: mod.icon ?? ""
                    name: mod.name
                    more: mod.by ? qsTr("by %1").arg(mod.by) : ""
                    about: [mod.downloads >= 0 ? qsTr("%1 downloads").arg(Number(mod.downloads).toLocaleString(Qt.locale(), "f", 0)) : mod.likes > 0 ? qsTr("%1 likes").arg(mod.likes) : "",
                            mod.about ?? ""].filter(t => t).join("  ·  ")
                    IconButton { visible: !!entry.mod.page; icon: Icons.open; tip: qsTr("Its page"); onClicked: Qt.openUrlExternally(entry.mod.page) }
                    Button { anchors.verticalCenter: parent.verticalCenter; opacity: root.busy || entry.mod.installed ? 0.38 : 1; kind: entry.mod.installed ? "text" : "tonal"; icon: entry.mod.installed ? Icons.check : Icons.download; text: entry.mod.installed ? qsTr("Installed") : qsTr("Install"); onClicked: if (!root.busy && !entry.mod.installed) root.mods.install(root.gameId, entry.mod.key) }
                }
            }
            Button { visible: root.browsing && !!root.found.more && root.found.state !== "loading"; anchors.horizontalCenter: parent.horizontalCenter; kind: "text"; icon: Icons.chevronDown; text: qsTr("Show more"); onClicked: root.look(true) }

            // Which game on that site
            Repeater {
                model: root.asking ? (root.place.candidates ?? []).length : 0
                Entry {
                    required property int index
                    readonly property var game: (root.place.candidates ?? [])[index] ?? ({ id: "", name: "" })
                    pressable: true
                    plain: true
                    name: game.name
                    onPressed: { root.finding = false; root.mods.chooseSite(root.gameId, root.tab, game.id, game.name) }
                }
            }
            Button { visible: root.finding && !!root.place.id; kind: "text"; icon: Icons.back; text: qsTr("Keep %1").arg(root.place.name ?? ""); onClicked: { root.finding = false; root.mods.chooseSite(root.gameId, root.tab, root.place.id, root.place.name) } }

            // Steam's own
            Repeater {
                model: root.tab === "workshop" && !root.question ? root.workshop.length : 0
                Entry {
                    required property int index
                    readonly property var item: root.workshop[index] ?? ({ name: "" })
                    pressable: true
                    picture: item.icon ?? ""
                    name: item.name || qsTr("Item %1").arg(item.id ?? "")
                    about: Qt.locale().formattedDataSize(item.size ?? 0) + "  ·  " + qsTr("updated %1").arg(Theme.moment(item.when ?? 0))
                    onPressed: Qt.openUrlExternally("steam://url/CommunityFilePage/" + item.id)
                    Icon { anchors.verticalCenter: parent.verticalCenter; path: Icons.steam; size: 20; color: Theme.textMuted }
                }
            }

            Line {
                topPadding: 40
                horizontalAlignment: Text.AlignHCenter
                visible: text !== "" && !root.question
                text: root.tab === "installed" ? ""
                    : root.tab === "workshop" ? (root.workshop.length ? "" : qsTr("Nothing from the Workshop is installed for this game."))
                    : root.place.state === "key" ? qsTr("mod.io needs a free key of your own. Settings has a place for it.")
                    : root.place.state === "loading" ? qsTr("Looking for the game on %1…").arg(root.siteName)
                    : root.place.state === "failed" || root.place.state === "other" ? root.place.note
                    : root.place.state === "none" && root.tab === "thunderstore" ? qsTr("Thunderstore has no mods for this game.")
                    : root.asking ? ((root.place.candidates ?? []).length ? "" : qsTr("No game with that name on %1. Try another one above.").arg(root.siteName))
                    : root.found.state === "loading" ? (root.items.length ? "" : qsTr("Loading…"))
                    : root.found.state === "failed" ? qsTr("%1 couldn't be reached.").arg(root.siteName)
                    : root.found.state === "ready" && !root.items.length ? qsTr("Nothing found.") : ""
            }
            Button { visible: root.place.state === "key"; anchors.horizontalCenter: parent.horizontalCenter; icon: Icons.cog; text: qsTr("Open settings"); onClicked: { root.close(); root.settings() } }
        }
    }

    // ---- What's going on

    Row {
        id: hint
        width: parent.width
        spacing: 12
        visible: root.tab === "installed" && !root.busy && !root.question && (!!root.now.missing || !!root.now.note || !!root.now.options)
        Icon { id: sign; anchors.verticalCenter: parent.verticalCenter; path: Icons.warning; size: 22; color: Theme.yellow }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 34 - (fix.visible ? fix.width + 12 : 0)
            text: root.now.missing ? qsTr("Some files of these mods aren't in the game's folder any more.")
                : root.now.note ? root.now.note
                : qsTr("Mods work from the game's second start on, as Steam sets up its Windows folder at the first. For right away, paste this into its launch options: %1").arg(root.now.options ?? "")
            color: Theme.textDim
            wrapMode: Text.Wrap
            font { family: Theme.font; pixelSize: Theme.textSmall }
        }
        Button {
            id: fix
            anchors.verticalCenter: parent.verticalCenter
            visible: !!root.now.missing || (!root.now.note && !!root.now.options)
            icon: root.now.missing ? Icons.wrench : Icons.copy
            text: root.now.missing ? qsTr("Put them back") : qsTr("Copy")
            onClicked: root.now.missing ? root.mods.repair(root.gameId) : Library.copyText(root.now.options)
        }
    }
    Row {
        width: parent.width
        spacing: 12
        Column {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - buttons.width - 12
            spacing: 8
            visible: root.busy && !root.question && root.now.title !== ""
            Text {
                width: parent.width
                text: (({ looking: qsTr("Looking up %1…"), downloading: qsTr("Downloading %1…"), unpacking: qsTr("Unpacking %1…"), placing: qsTr("Changing the game's folder…") })[root.now.step] ?? "").replace("%1", root.now.title ?? "")
                textFormat: Text.PlainText
                color: Theme.text
                elide: Text.ElideRight
                font { family: Theme.font; pixelSize: Theme.textSmall; weight: Font.Medium }
            }
            Rectangle {
                width: parent.width; height: 6; radius: 3
                color: Theme.surfaceHighest
                Rectangle { width: Math.max(6, parent.width * (root.now.progress ?? 0)); height: 6; radius: 3; color: Theme.blue; Behavior on width { NumberAnimation { duration: Theme.medium } } }
            }
        }
        Item { width: parent.width - buttons.width - 12; height: 1; visible: !parent.children[0].visible }
        Row {
            id: buttons
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            Button { visible: root.tab === "workshop" && !root.busy; icon: Icons.steam; text: qsTr("Open the Workshop"); onClicked: Qt.openUrlExternally("steam://url/SteamWorkshopPage/" + root.steam) }
            Button { visible: root.busy && root.now.step !== "placing"; kind: "text"; text: qsTr("Stop"); onClicked: root.mods.cancel(root.gameId) }
            Button { text: qsTr("Done"); onClicked: root.close() }
        }
    }
}
