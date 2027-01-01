import QtQuick

// A game that closed right after starting, or doesn't start at all: what its output says about it, and
// what can be tried from here.
Dialog {
    id: root
    property string gameId
    property string what // what just happened; "" when it was opened by hand
    readonly property bool asked: what === ""
    readonly property var game: Library.get(gameId, Library.revision)
    property var facts: ({})
    readonly property var found: facts.found ?? []
    readonly property bool playing: !!game.state
    readonly property bool choosable: !!facts.windows && !facts.launched && !facts.steam
    signal play(bool plain, bool detailed)
    signal act(string action, string value)
    signal copied()
    width: Math.min(720, maxWidth)
    title: asked ? qsTr("When %1 doesn't start").arg(game.name ?? "") : what
    initial: again.visible ? again : done

    function show(id, happened) {
        gameId = id; what = happened
        Library.compat.open(id)
        look()
        output.shown = false
        scroller.contentY = 0
        open()
    }
    function look() { facts = Library.trouble(gameId) }
    function start(plain, detailed) { close(); play(plain, detailed) }
    Connections { target: Library.compat; enabled: root.visible; function onChanged() { root.look() } }

    component Label: Text { color: Theme.text; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
    component Note: Text { width: parent.width; color: Theme.textMuted; wrapMode: Text.Wrap; font { family: Theme.font; pixelSize: Theme.textSmall } }

    Flickable {
        id: scroller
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
            bottomPadding: 4
            spacing: 12

            Repeater {
                model: root.found.length
                Rectangle {
                    id: finding
                    required property int index
                    readonly property var it: root.found[index] ?? {}
                    readonly property string does: ({ components: qsTr("Install"), allow: qsTr("Allow it"), options: qsTr("Launch options"), check: root.facts.repairable || root.facts.steam ? qsTr("Check files") : "",
                                                      steam: qsTr("Open Steam"), mods: qsTr("Mods"), storage: qsTr("Storage") })[it.action] ?? ""
                    width: content.width
                    height: Math.max(words.implicitHeight, fix.visible ? fix.height : 0) + 28
                    radius: Theme.radiusLarge
                    color: Theme.surfaceHighest
                    Icon { id: mark; anchors { left: parent.left; leftMargin: 16; top: parent.top; topMargin: 15 } path: Icons.warning; size: 20; color: Theme.yellow }
                    Column {
                        id: words
                        anchors { left: mark.right; leftMargin: 14; right: fix.visible ? fix.left : parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
                        spacing: 2
                        Label { width: parent.width; text: finding.it.text ?? ""; wrapMode: Text.Wrap }
                        Note { text: finding.it.about ?? "" }
                    }
                    Button {
                        id: fix
                        visible: finding.does !== ""
                        anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
                        text: finding.does
                        onClicked: { root.close(); root.act(finding.it.action, finding.it.value) }
                    }
                }
            }
            Text {
                visible: root.found.length === 0
                width: parent.width
                text: root.facts.steam ? qsTr("Steam keeps what its games say to itself, so there's nothing to go by here.")
                    : root.facts.launched ? qsTr("The launcher keeps what its games say to itself, so there's nothing to go by here.")
                    : (root.facts.log ?? []).length ? qsTr("Nothing in its output is known to be a cause.") : qsTr("It left no output.")
                color: Theme.textDim
                wrapMode: Text.Wrap
                font { family: Theme.font; pixelSize: Theme.textBody }
            }

            Label { text: qsTr("What you can try"); topPadding: 6 }
            Item {
                visible: root.choosable
                width: parent.width
                height: Math.max(versions.implicitHeight, version.height)
                Column {
                    id: versions
                    anchors { left: parent.left; right: version.left; rightMargin: 16; verticalCenter: parent.verticalCenter }
                    Label { text: qsTr("Another Proton version") }
                    Note { text: qsTr("What helps most often. It stays chosen for this game.") }
                }
                ProtonPicker { id: version; anchors { right: parent.right; verticalCenter: parent.verticalCenter } forGame: true; value: root.game.proton ?? ""; onPicked: v => { Library.setProton(root.gameId, v); again.forceActiveFocus(Qt.TabFocusReason) } }
            }
            Flow {
                width: parent.width
                spacing: 8
                Button { id: again; visible: !!root.game.installed; enabled: !root.playing; kind: "filled"; icon: Icons.play; text: qsTr("Play again"); onClicked: root.start(false, false) }
                Button { visible: !!root.facts.switches; enabled: !root.playing; icon: Icons.play; text: qsTr("Once without switches and options"); onClicked: root.start(true, false) }
                Button { visible: root.choosable; enabled: !root.playing; icon: Icons.play; text: qsTr("Once with a detailed log"); onClicked: root.start(false, true) }
                Button { visible: root.choosable; icon: Icons.box; text: qsTr("Install components…"); onClicked: { root.close(); root.act("components", "") } }
                Button { visible: !!root.facts.repairable || !!root.facts.steam; enabled: !root.playing; icon: Icons.wrench; text: qsTr("Check files"); onClicked: { root.close(); root.act("check", "") } }
                Button { visible: !!root.facts.steam; icon: Icons.steam; text: qsTr("Its properties in Steam"); onClicked: root.act("properties", "") }
                Button { icon: Icons.open; text: qsTr("ProtonDB"); visible: page !== ""; readonly property string page: { Library.compat.revision; return root.facts.windows || root.facts.steam ? Library.compat.info(root.gameId, Library.compat.revision).page ?? "" : "" } onClicked: Qt.openUrlExternally(page) }
            }
            Note { visible: root.choosable; text: root.facts.detailed ? qsTr("This has Proton's detailed log in it, from the last start.") : qsTr("Proton says little by itself. A detailed log shows what's missing, but the game is slower meanwhile and the file can get large, so it's only for one start.") }
            Note { visible: !!root.facts.steam; text: qsTr("Steam chooses the Proton version for its own games: in the game's properties, under Compatibility.") }

            Column {
                id: output
                property bool shown: false
                visible: (root.facts.log ?? []).length > 0
                width: parent.width
                spacing: 8
                Row {
                    spacing: 8
                    Button { icon: output.shown ? Icons.chevronUp : Icons.chevronDown; text: output.shown ? qsTr("Hide its output") : qsTr("Show its output"); onClicked: output.shown = !output.shown }
                    Button { icon: Icons.copy; text: qsTr("Copy it"); onClicked: { Library.copyText(Library.troubleText(root.gameId)); root.copied() } }
                    Button { icon: Icons.folder; text: qsTr("Open the whole file"); onClicked: Qt.openUrlExternally("file://" + encodeURI(root.facts.file)) }
                }
                Rectangle {
                    visible: output.shown
                    width: parent.width
                    height: lines.implicitHeight + 24
                    radius: Theme.radiusMedium
                    color: Theme.bg
                    border { width: 1; color: Theme.outline }
                    Text {
                        id: lines
                        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 12 }
                        text: output.shown ? (root.facts.log ?? []).join("\n") : ""
                        textFormat: Text.PlainText
                        color: Theme.textDim
                        wrapMode: Text.WrapAnywhere
                        font { family: "monospace"; pixelSize: Theme.textSmall }
                    }
                }
            }
        }
    }
    Item {
        width: parent.width
        height: done.height
        Button {
            visible: !root.asked
            kind: "text"
            text: qsTr("Don't open this for this game")
            onClicked: { Library.setHelps(root.gameId, false); root.close() }
        }
        Button { id: done; anchors.right: parent.right; kind: "text"; text: qsTr("Close"); onClicked: root.close() }
    }
}
