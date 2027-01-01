import QtQuick

// Making a collection, or changing one: its name, and whether it's filled by hand or by a rule.
Dialog {
    id: root
    readonly property var collections: Library.collections
    property string collectionId // "" for a new one
    property string game         // put into a new one right away
    property bool auto: false
    property var tags: []
    property string source: ""
    property string played: ""
    property string installed: ""
    property string length: ""
    property var known: []
    property bool allTags: false
    readonly property var rule: {
        const r = {}
        if (tags.length) r.tags = tags
        if (source) r.source = source
        if (played) r.played = played
        if (installed) r.installed = installed === "yes"
        if (length) r.length = length
        return r
    }
    readonly property bool ruled: Object.keys(rule).length > 0
    readonly property var playedOptions: [{ label: qsTr("Any"), value: "" }, { label: qsTr("Never"), value: "never" }, { label: qsTr("Under 2 hours"), value: "little" }, { label: qsTr("Played"), value: "yes" }]
    readonly property var lengthOptions: [{ label: qsTr("Any"), value: "" }, { label: qsTr("Under 5 hours"), value: "short" }, { label: qsTr("5 to 20"), value: "medium" }, { label: qsTr("20 to 50"), value: "long" }, { label: qsTr("Over 50"), value: "huge" }]
    // What it could be called, when nothing is typed
    readonly property string suggestion: !auto ? "" : [
        played === "never" ? qsTr("Never played") : played === "little" ? qsTr("Barely played") : played === "yes" ? qsTr("Played") : "",
        tags.slice(0, 3).join(", "), source ? Theme.sourceName(source) : "", installed === "yes" ? qsTr("Installed") : installed === "no" ? qsTr("Not installed") : "",
        length === "short" ? qsTr("Under 5 hours") : length === "medium" ? qsTr("5 to 20 hours") : length === "long" ? qsTr("20 to 50 hours") : length === "huge" ? qsTr("Over 50 hours") : ""].filter(t => t).join(" · ")
    signal made(string id)
    width: Math.min(680, maxWidth)
    title: collectionId === "" ? qsTr("New collection") : qsTr("Change the collection")
    initial: name

    function begin(gameId) {
        collectionId = ""; game = gameId ?? ""; auto = false; name.text = ""
        tags = []; source = ""; played = ""; installed = ""; length = ""; allTags = false
        known = collections.tags()
        open()
    }
    function edit(id) {
        const c = collections.list.find(l => l.id === id)
        if (!c) return
        begin("")
        collectionId = id; auto = c.auto; name.text = c.name
        tags = c.rule.tags ?? []; source = c.rule.source ?? ""; played = c.rule.played ?? ""; length = c.rule.length ?? ""
        installed = c.rule.installed === undefined ? "" : c.rule.installed ? "yes" : "no"
    }
    function toggle(tag) { tags = tags.includes(tag) ? tags.filter(t => t !== tag) : tags.concat([tag]) }
    function save() {
        const title = name.text.trim() || suggestion
        if (!title || auto && !ruled) return
        if (collectionId !== "") { collections.edit(collectionId, title, auto ? rule : {}); close(); return }
        const id = collections.create(title, auto ? rule : {})
        if (game !== "") collections.put(id, [game], true)
        close()
        made(id)
    }

    component Label: Text { color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall; weight: Font.Medium } }

    TextEntry { id: name; width: parent.width; icon: Icons.collections; placeholder: root.suggestion || qsTr("Name"); onAccepted: root.save() }
    Segmented {
        visible: root.game === ""
        options: [{ label: qsTr("I choose the games"), value: false }, { label: qsTr("Fills itself"), value: true }]
        current: root.auto
        onPicked: v => root.auto = v
    }
    Flickable {
        id: scroller
        visible: root.auto
        width: parent.width
        height: Math.min(rules.implicitHeight, root.maxHeight - 330)
        contentHeight: rules.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        WheelScroll { flickable: scroller }
        Column {
            id: rules
            x: 4 // room for the focus rings
            width: parent.width - 8
            topPadding: 4
            bottomPadding: 4
            spacing: 10
            Label { text: root.known.length ? qsTr("Any of these") : qsTr("Genres show up here once they've been looked up online.") }
            Flow {
                width: parent.width
                spacing: 8
                Repeater {
                    // Chosen ones stay in sight, also when they're further down the list
                    model: root.known.filter((t, i) => root.allTags || i < 18 || root.tags.includes(t.name)).slice(0, 120)
                    Chip { required property var modelData; text: modelData.name; note: modelData.count; checked: root.tags.includes(modelData.name); onClicked: root.toggle(modelData.name) }
                }
                Chip { visible: !root.allTags && root.known.length > 18; icon: Icons.dots; text: qsTr("More"); onClicked: root.allTags = true }
            }
            Label { topPadding: 6; text: qsTr("From") }
            Flow {
                width: parent.width
                spacing: 8
                Repeater {
                    model: [""].concat(["steam", "epic", "gog", "itch", "humble", "ea", "ubisoft", "battlenet", "minecraft", "own", "rom"].filter(s => Library.hasSource(s)))
                    Chip { required property string modelData; icon: modelData ? Theme.sourceIcon(modelData) : ""; text: modelData ? Theme.sourceName(modelData) : qsTr("Anywhere"); checked: root.source === modelData; onClicked: root.source = modelData }
                }
            }
            Label { topPadding: 6; text: qsTr("Played") }
            Segmented { options: root.playedOptions; current: root.played; onPicked: v => root.played = v }
            Label { topPadding: 6; text: qsTr("On this computer") }
            Segmented { options: [{ label: qsTr("Any"), value: "" }, { label: qsTr("Installed"), value: "yes" }, { label: qsTr("Not installed"), value: "no" }]; current: root.installed; onPicked: v => root.installed = v }
            Label { visible: Library.beats.any || root.length !== ""; topPadding: 6; text: qsTr("How long it takes") }
            Segmented { visible: Library.beats.any || root.length !== ""; options: root.lengthOptions; current: root.length; onPicked: v => root.length = v }
        }
    }
    Item {
        width: parent.width
        height: 40
        Text {
            anchors.verticalCenter: parent.verticalCenter
            readonly property int fits: root.visible && root.auto && root.ruled ? root.collections.countFor(root.rule) : 0
            text: !root.auto ? "" : !root.ruled ? qsTr("Choose at least one thing") : fits === 1 ? qsTr("1 game fits now") : qsTr("%1 games fit now").arg(fits)
            color: root.auto && root.ruled ? Theme.green : Theme.textMuted
            font { family: Theme.font; pixelSize: Theme.textBody }
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            Button { kind: "text"; text: qsTr("Cancel"); onClicked: root.close() }
            Button { kind: "filled"; icon: Icons.check; text: root.collectionId === "" ? qsTr("Create") : qsTr("Save"); enabled: (name.text.trim() !== "" || root.suggestion !== "") && (!root.auto || root.ruled); onClicked: root.save() }
        }
    }
}
