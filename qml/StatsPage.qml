import QtQuick
import QtQuick.Layouts

// What was played: a day, week, month or year at a time, or everything there is. A bar opens the day
// or month it's for, and there's a way back.
Flickable {
    id: page
    contentHeight: col.implicitHeight + Theme.edge + 72
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    WheelScroll { flickable: page }
    signal openGame(string id)
    signal review()

    property string range: "week"
    property int offset: 0
    property var origin: null // { range, offset, label }: where a day or month was opened from
    readonly property bool all: range === "all"
    readonly property bool day: range === "day"
    readonly property var stats: visible ? Library.stats.of(range, offset, Library.revision) : last
    property var last: ({ bars: [], top: [], sources: [], longest: {}, dayList: [], sessions: [] })
    onStatsChanged: if (visible) last = stats
    readonly property real peak: Math.max(1, ...stats.bars.map(b => b.seconds))

    function reset() { contentY = 0 }
    function toEnd() { contentY = Math.max(0, contentHeight - height) }
    function change(to) { origin = null; range = to; offset = 0 }
    function look(to, at) {
        origin = { range: range, offset: offset, label: stats.label, before: origin }
        range = to; offset = at; contentY = 0
        back.forceActiveFocus(Qt.TabFocusReason)
    }
    function goBack() {
        const o = origin
        origin = o.before; range = o.range; offset = o.offset; contentY = 0
        if (!origin) Nav.first(col)
    }
    function clock(secs) { return new Date(secs * 1000).toLocaleTimeString(Qt.locale(), Locale.ShortFormat) }
    Keys.onPressed: event => {
        if (!origin || (event.key !== Qt.Key_Escape && event.key !== Qt.Key_Back)) return
        event.accepted = true
        goBack()
    }
    // Short, for places without room: "45 min", "3.2 h"
    function short(secs) { return secs <= 0 ? "" : Theme.duration(secs) }
    function difference() {
        const s = stats
        if (all || s.first || (!s.before && !s.seconds)) return ""
        const than = day ? qsTr("the day before") : range === "week" ? qsTr("the week before") : range === "month" ? qsTr("the month before") : qsTr("the year before")
        const d = s.seconds - s.before
        if (offset === 0) return qsTr("%1 in %2").arg(s.before ? Theme.duration(s.before) : qsTr("nothing")).arg(than)
        return Math.abs(d) < 60 ? qsTr("as much as %1").arg(than) : d > 0 ? qsTr("%1 more than %2").arg(Theme.duration(d)).arg(than) : qsTr("%1 less than %2").arg(Theme.duration(-d)).arg(than)
    }

    component Tile: Rectangle {
        id: tile
        property string icon
        property color accent
        property string value
        property string label
        property int lobes: 8
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        implicitHeight: 92
        radius: Theme.radiusXL
        color: Theme.surface
        border { width: 1; color: Theme.outlineDim }
        ExpressiveShape {
            id: mark
            anchors { left: parent.left; leftMargin: Theme.edge; verticalCenter: parent.verticalCenter }
            width: 44; height: 44
            color: Theme.tint(tile.accent, 0.16)
            lobesA: tile.lobes; depthA: 0.09
            Icon { anchors.centerIn: parent; path: tile.icon; size: 22; color: tile.accent }
        }
        Column {
            anchors { left: mark.right; leftMargin: 14; right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
            Text { width: parent.width; text: tile.value; color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textHeadline; weight: Font.Medium } }
            Text { width: parent.width; text: tile.label; color: Theme.textMuted; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textSmall } }
        }
    }

    component Line: Rectangle {
        id: line
        property string lead
        property real leadWidth: 120
        property var games: []
        property string text
        property real time: 0
        property bool navigable: true
        signal chosen()
        activeFocusOnTab: true
        readonly property bool current: activeFocus && Input.device !== "mouse"
        Layout.fillWidth: true
        implicitHeight: 56
        radius: Theme.radiusMedium
        color: current ? Theme.primaryContainer : lineArea.containsMouse ? Theme.surfaceHigh : "transparent"
        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) chosen() }
        Keys.onEnterPressed: chosen()
        Keys.onSpacePressed: event => { if (!event.isAutoRepeat) chosen() }
        Text { id: leadText; x: 14; width: line.leadWidth; anchors.verticalCenter: parent.verticalCenter; text: line.lead; elide: Text.ElideRight; color: line.current ? Theme.text : Theme.textDim; font { family: Theme.font; pixelSize: Theme.textBody } }
        Row {
            id: covers
            anchors { left: leadText.right; leftMargin: 10; verticalCenter: parent.verticalCenter }
            spacing: 6
            Repeater {
                model: line.games.length
                Rectangle {
                    required property int index
                    readonly property string file: Library.get(line.games[index]?.id ?? "").cover ?? ""
                    width: 28; height: 42; radius: 5
                    color: Theme.surfaceHighest
                    Image { anchors.fill: parent; source: parent.file ? Theme.art(parent.file, 5) : ""; sourceSize: Qt.size(56, 84); asynchronous: true }
                    Icon { anchors.centerIn: parent; visible: !parent.file; path: Icons.controller; size: 16; color: Theme.textMuted }
                }
            }
        }
        Text { anchors { left: covers.right; leftMargin: 14; right: lineTime.left; rightMargin: 14; verticalCenter: parent.verticalCenter } text: line.text; elide: Text.ElideRight; color: Theme.text; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
        Text { id: lineTime; anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter } text: Theme.duration(line.time); color: Theme.textDim; font { family: Theme.font; pixelSize: Theme.textBody } }
        MouseArea { id: lineArea; anchors.fill: parent; hoverEnabled: Input.device === "mouse"; cursorShape: Qt.PointingHandCursor; onClicked: line.chosen() }
    }

    ColumnLayout {
        id: col
        x: Theme.edge
        y: Theme.edge
        width: Math.min(page.width - 2 * Theme.edge, 1100)
        spacing: Theme.pad

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            IconButton { id: back; visible: !!page.origin; icon: Icons.back; onClicked: page.goBack() }
            Text { text: qsTr("Stats"); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textHeadline; weight: Font.Medium } }
            Item { Layout.fillWidth: true }
            Button { icon: Icons.yearReview; text: qsTr("Year in review"); onClicked: page.review() }
            Segmented {
                options: [{ label: qsTr("Day"), value: "day" }, { label: qsTr("Week"), value: "week" }, { label: qsTr("Month"), value: "month" }, { label: qsTr("Year"), value: "year" }, { label: qsTr("All time"), value: "all" }]
                current: page.range
                onPicked: v => page.change(v)
            }
            IconButton { visible: !page.all; icon: Icons.left; tip: qsTr("Earlier"); enabled: !page.stats.first; onClicked: --page.offset }
            IconButton { visible: !page.all; icon: Icons.right; tip: qsTr("Later"); enabled: page.offset < 0; onClicked: ++page.offset }
        }

        Card {
            Layout.fillWidth: true
            title: page.stats.label ?? ""
            subtitle: page.all ? qsTr("The bars show the last 12 months") : page.difference()
            icon: Icons.clock
            accent: Theme.blue
            lobes: 12; hoverLobes: 9
            value: page.stats.seconds ? page.short(page.stats.seconds).replace(/\s(\S+)$/, "") : "0"
            unit: page.stats.seconds ? page.short(page.stats.seconds).split(" ").pop() : "h"

            Item {
                id: chart
                Layout.fillWidth: true
                implicitHeight: 210
                readonly property real slot: width / Math.max(1, page.stats.bars.length)
                property int hovered: -1 // by the mouse
                property int marked: -1  // by the keyboard or controller
                readonly property int told: hovered >= 0 ? hovered : marked
                Repeater {
                    model: page.stats.bars.length // a number, so a bar keeps the focus when its time changes
                    Item {
                        id: bar
                        required property int index
                        readonly property var modelData: page.stats.bars[index] ?? ({ seconds: 0, label: "", tip: "" })
                        readonly property bool opens: !!modelData.to && modelData.seconds > 0
                        readonly property bool current: activeFocus && Input.device !== "mouse"
                        property bool navigable: opens
                        activeFocusOnTab: opens
                        onCurrentChanged: if (current) chart.marked = index; else if (chart.marked === index) chart.marked = -1
                        Component.onDestruction: if (chart.marked === index) chart.marked = -1
                        function choose() { if (opens) page.look(modelData.to, modelData.offset) }
                        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) choose() }
                        Keys.onEnterPressed: choose()
                        Keys.onSpacePressed: event => { if (!event.isAutoRepeat) choose() }
                        readonly property bool wide: chart.slot > 44
                        x: index * chart.slot
                        width: chart.slot
                        height: chart.height
                        Rectangle {
                            id: track
                            anchors { horizontalCenter: parent.horizontalCenter; bottom: name.top; bottomMargin: 8 }
                            width: Math.min(56, chart.slot * (bar.wide ? 0.62 : 0.72))
                            height: bar.modelData.seconds > 0 ? Math.max(8, (chart.height - 52) * bar.modelData.seconds / page.peak) : 4
                            radius: Math.min(width / 2, height / 2, 14)
                            color: bar.modelData.seconds <= 0 ? Theme.surfaceHighest : bar.modelData.now ? Theme.blue : Theme.tint(Theme.blue, hover.hovered || bar.current ? 0.75 : 0.5)
                            opacity: bar.modelData.future ? 0.45 : 1
                            FocusRing { target: bar; radius: track.radius + 4 }
                            Behavior on height { NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springDefault } }
                        }
                        Text {
                            anchors { horizontalCenter: parent.horizontalCenter; bottom: track.top; bottomMargin: 5 }
                            visible: bar.wide && (!page.day || bar.modelData.seconds >= 60)
                            text: page.short(bar.modelData.seconds)
                            color: bar.modelData.now ? Theme.text : Theme.textMuted
                            font { family: Theme.font; pixelSize: Theme.textSmall }
                        }
                        Text {
                            id: name
                            anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom }
                            // Days of a month don't all fit
                            text: bar.wide || bar.index % 5 === 0 || chart.slot > 26 ? bar.modelData.label : ""
                            height: 16
                            color: bar.modelData.now ? Theme.text : Theme.textMuted
                            font { family: Theme.font; pixelSize: Theme.textSmall; weight: bar.modelData.now ? Font.Medium : Font.Normal }
                        }
                        TapHandler { enabled: bar.opens; onTapped: bar.choose() }
                        HoverHandler { id: hover; cursorShape: bar.opens ? Qt.PointingHandCursor : Qt.ArrowCursor; enabled: Input.device === "mouse"; onHoveredChanged: chart.hovered = hovered ? bar.index : chart.hovered === bar.index ? -1 : chart.hovered }
                    }
                }
                Rectangle {
                    readonly property var bar: page.stats.bars[chart.told]
                    visible: !!bar
                    z: 2
                    x: Math.max(0, Math.min(chart.width - width, (chart.told + 0.5) * chart.slot - width / 2))
                    y: -14
                    width: tipText.implicitWidth + 24
                    height: 30
                    radius: 15
                    color: Theme.surfaceHighest
                    Text { id: tipText; anchors.centerIn: parent; text: parent.bar ? parent.bar.tip + "  ·  " + (page.short(parent.bar.seconds) || qsTr("nothing")) : ""; color: Theme.text; font { family: Theme.font; pixelSize: Theme.textSmall } }
                }
            }
        }

        GridLayout {
            Layout.fillWidth: true
            columns: col.width < 900 ? 2 : 4
            rowSpacing: Theme.pad; columnSpacing: Theme.pad
            Tile { icon: Icons.games; accent: Theme.purple; lobes: 6; value: page.stats.games ?? 0; label: page.stats.games === 1 ? qsTr("game played") : qsTr("games played") }
            Tile { visible: page.day; icon: Icons.playing; accent: Theme.green; lobes: 10; value: page.stats.sessions.length; label: page.stats.sessions.length === 1 ? qsTr("time a game was started") : qsTr("times a game was started") }
            Tile { visible: page.day; icon: Icons.clock; accent: Theme.orange; lobes: 7; value: page.stats.sessions.length ? page.clock(page.stats.sessions[0].from) : "–"; label: page.stats.sessions.length ? qsTr("first start, until %1").arg(page.clock(Math.max(...page.stats.sessions.map(s => s.to)))) : qsTr("first start") }
            Tile { visible: !page.day; icon: Icons.calendar; accent: Theme.green; lobes: 10; value: page.stats.days ?? 0; label: page.stats.days === 1 ? qsTr("day with a game") : qsTr("days with a game") }
            Tile { visible: !page.day; icon: Icons.playing; accent: Theme.orange; lobes: 7; value: page.stats.streak ?? 0; label: page.stats.streak === 1 ? qsTr("day in a row at most") : qsTr("days in a row at most") }
            Tile { icon: Icons.trophy; accent: Theme.yellow; lobes: 9; value: page.short(page.stats.longest.seconds ?? 0) || "–"; label: page.stats.longest.name ? qsTr("longest at once, %1").arg(page.stats.longest.name) : qsTr("longest at once") }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.pad
            Card {
                Layout.fillWidth: true
                Layout.preferredWidth: 3
                Layout.alignment: Qt.AlignTop
                title: qsTr("Most played")
                icon: Icons.trophy
                accent: Theme.yellow
                lobes: 8; hoverLobes: 10
                Text {
                    visible: page.stats.top.length === 0
                    text: page.offset === 0 && !page.all ? qsTr("Nothing yet. It fills up as you play.") : qsTr("Nothing was played.")
                    color: Theme.textMuted
                    font { family: Theme.font; pixelSize: Theme.textBody }
                }
                Column {
                    Layout.fillWidth: true
                    spacing: 4
                    Repeater {
                        model: page.stats.top.length
                        Rectangle {
                            id: row
                            required property int index
                            readonly property var modelData: page.stats.top[index] ?? ({ id: "", name: "", seconds: 0 })
                            property bool navigable: true
                            activeFocusOnTab: true
                            readonly property bool current: activeFocus && Input.device !== "mouse"
                            width: parent.width
                            height: 64
                            radius: Theme.radiusMedium
                            color: current ? Theme.primaryContainer : area.containsMouse ? Theme.surfaceHigh : "transparent"
                            Keys.onReturnPressed: event => { if (!event.isAutoRepeat) page.openGame(modelData.id) }
                            Keys.onEnterPressed: page.openGame(modelData.id)
                            Keys.onSpacePressed: event => { if (!event.isAutoRepeat) page.openGame(modelData.id) }
                            Rectangle {
                                id: cover
                                readonly property string file: Library.get(row.modelData.id).cover ?? ""
                                anchors { left: parent.left; leftMargin: 8; verticalCenter: parent.verticalCenter }
                                width: 34; height: 51; radius: 6
                                color: Theme.surfaceHighest
                                Image { anchors.fill: parent; source: cover.file ? Theme.art(cover.file, 6) : ""; sourceSize: Qt.size(68, 102); asynchronous: true }
                                Icon { anchors.centerIn: parent; visible: !cover.file; path: Icons.controller; size: 18; color: Theme.textMuted }
                            }
                            Text {
                                anchors { left: cover.right; leftMargin: 14; right: time.left; rightMargin: 12; top: parent.top; topMargin: 12 }
                                text: row.modelData.name
                                color: Theme.text
                                elide: Text.ElideRight
                                font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium }
                            }
                            Text { id: time; anchors { right: parent.right; rightMargin: 14; top: parent.top; topMargin: 12 } text: Theme.duration(row.modelData.seconds); color: Theme.textDim; font { family: Theme.font; pixelSize: Theme.textBody } }
                            Rectangle {
                                anchors { left: cover.right; leftMargin: 14; right: parent.right; rightMargin: 14; bottom: parent.bottom; bottomMargin: 14 }
                                height: 8; radius: 4
                                color: Theme.surfaceHighest
                                Rectangle {
                                    width: Math.max(8, parent.width * row.modelData.seconds / Math.max(1, page.stats.top[0]?.seconds ?? 1)); height: 8; radius: 4
                                    color: row.index === 0 ? Theme.yellow : Theme.tint(Theme.yellow, 0.55)
                                    Behavior on width { NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springDefault } }
                                }
                            }
                            MouseArea { id: area; anchors.fill: parent; hoverEnabled: Input.device === "mouse"; cursorShape: Qt.PointingHandCursor; onClicked: page.openGame(row.modelData.id) }
                        }
                    }
                }
            }
            Card {
                Layout.fillWidth: true
                Layout.preferredWidth: 2
                Layout.alignment: Qt.AlignTop
                visible: page.stats.sources.length > 0
                title: qsTr("Where from")
                icon: Icons.games
                accent: Theme.cyan
                lobes: 6; hoverLobes: 8
                Repeater {
                    model: page.stats.sources
                    ColumnLayout {
                        id: from
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 8
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            Icon { path: Theme.sourceIcon(from.modelData.source); size: 20; color: Theme.textDim }
                            Text { Layout.fillWidth: true; text: Theme.sourceName(from.modelData.source); color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textBody } }
                            Text { text: Theme.duration(from.modelData.seconds); color: Theme.textDim; font { family: Theme.font; pixelSize: Theme.textBody } }
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: 8; radius: 4
                            color: Theme.surfaceHighest
                            Rectangle { width: Math.max(8, parent.width * from.modelData.seconds / Math.max(1, page.stats.seconds)); height: 8; radius: 4; color: Theme.cyan }
                        }
                    }
                }
            }
        }
        // One day: what was played when
        Card {
            Layout.fillWidth: true
            visible: page.day && page.stats.sessions.length > 0
            title: qsTr("Through the day")
            icon: Icons.clock
            accent: Theme.green
            lobes: 10; hoverLobes: 7
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                Repeater {
                    model: page.day ? page.stats.sessions.length : 0
                    Line {
                        id: session
                        required property int index
                        readonly property var one: page.stats.sessions[index] ?? ({ id: "", name: "", from: 0, to: 0, seconds: 0 })
                        lead: page.clock(one.from) + " – " + page.clock(one.to)
                        leadWidth: 150
                        games: [one]
                        text: one.name
                        time: one.seconds
                        onChosen: page.openGame(one.id)
                    }
                }
            }
        }
        // A week or month: its days
        Card {
            Layout.fillWidth: true
            visible: page.stats.dayList.length > 0
            title: qsTr("Day by day")
            icon: Icons.calendar
            accent: Theme.green
            lobes: 10; hoverLobes: 7
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                Repeater {
                    model: page.stats.dayList.length
                    Line {
                        id: date
                        required property int index
                        readonly property var one: page.stats.dayList[index] ?? ({ label: "", games: [], seconds: 0, offset: 0 })
                        lead: one.label
                        leadWidth: 120
                        games: one.games.slice(0, 4)
                        text: one.games.map(g => g.name).join(", ")
                        time: one.seconds
                        onChosen: page.look("day", one.offset)
                    }
                }
            }
        }
        Card {
            id: awards
            readonly property var sum: page.visible ? Library.achievements.totals(Library.achievements.revision) : ({ done: 0, total: 0, games: 0, complete: 0 })
            readonly property var newest: page.visible ? Library.achievements.newest(8, Library.achievements.revision) : []
            Layout.fillWidth: true
            visible: sum.done > 0
            title: qsTr("Achievements")
            subtitle: qsTr("%1 of %2 in %3 games").arg(sum.done.toLocaleString(Qt.locale(), "f", 0)).arg(sum.total.toLocaleString(Qt.locale(), "f", 0)).arg(sum.games)
                      + (sum.complete ? ", " + (sum.complete === 1 ? qsTr("1 of them with all") : qsTr("%1 of them with all").arg(sum.complete)) : "")
            icon: Icons.trophy
            accent: Theme.green
            lobes: 9; hoverLobes: 12
            GridLayout {
                Layout.fillWidth: true
                columns: width > 700 ? 2 : 1
                columnSpacing: 12
                rowSpacing: 4
                Repeater {
                    model: awards.newest
                    Rectangle {
                        id: award
                        required property var modelData
                        property bool navigable: true
                        activeFocusOnTab: true
                        readonly property bool current: activeFocus && Input.device !== "mouse"
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        implicitHeight: 64
                        radius: Theme.radiusMedium
                        color: current ? Theme.primaryContainer : awardArea.containsMouse ? Theme.surfaceHigh : "transparent"
                        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) page.openGame(modelData.id) }
                        Keys.onEnterPressed: page.openGame(modelData.id)
                        Keys.onSpacePressed: event => { if (!event.isAutoRepeat) page.openGame(modelData.id) }
                        NetImage { id: awardPicture; anchors { left: parent.left; leftMargin: 8; verticalCenter: parent.verticalCenter } width: 48; height: 48; radius: 10; source: Theme.picture(award.modelData.icon) }
                        Column {
                            anchors { left: awardPicture.right; leftMargin: 14; right: awardWhen.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                            spacing: 2
                            Text { width: parent.width; elide: Text.ElideRight; text: award.modelData.name; color: Theme.text; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                            Text { width: parent.width; elide: Text.ElideRight; text: award.modelData.game; color: award.current ? Theme.textDim : Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
                        }
                        Text { id: awardWhen; anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter } text: Theme.when(award.modelData.when); color: award.current ? Theme.textDim : Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
                        MouseArea { id: awardArea; anchors.fill: parent; hoverEnabled: Input.device === "mouse"; cursorShape: Qt.PointingHandCursor; onClicked: page.openGame(award.modelData.id) }
                    }
                }
            }
        }
        Text {
            Layout.fillWidth: true
            text: !page.stats.since ? qsTr("Sessions are counted from the first game you play with Pelihalli.")
                : page.all ? qsTr("Playtimes are the games' own. Days, bars and the longest time come from the sessions seen since %1.").arg(new Date(page.stats.since * 1000).toLocaleDateString(Qt.locale(), Locale.ShortFormat))
                : qsTr("From the sessions seen since %1. Games you hide aren't counted.").arg(new Date(page.stats.since * 1000).toLocaleDateString(Qt.locale(), Locale.ShortFormat))
            color: Theme.textMuted
            wrapMode: Text.Wrap
            font { family: Theme.font; pixelSize: Theme.textSmall }
        }
    }
}
