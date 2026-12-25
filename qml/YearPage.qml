import QtQuick
import QtQuick.Layouts

// A year to look back on.
Flickable {
    id: page
    contentHeight: col.implicitHeight + Theme.edge + 72
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    WheelScroll { flickable: page }
    signal openGame(string id)
    signal picture(var data)
    signal leave()

    property int year: new Date().getFullYear()
    property bool backButton: true
    readonly property var data_: visible ? Library.stats.year(year, Library.revision + Library.achievements.revision) : last
    property var last: ({})
    onData_Changed: if (visible) last = data_
    readonly property var years: data_.years ?? []
    readonly property int at: years.indexOf(year)
    readonly property bool timed: (data_.seconds ?? 0) > 0
    readonly property var games: data_.games ?? []
    readonly property var complete: data_.complete ?? []
    readonly property var best: games[0]
    readonly property var topGame: best ? Library.get(best.id) : ({})
    readonly property bool empty: !(data_.played > 0)

    function reset() { contentY = 0 }
    function toEnd() { contentY = Math.max(0, contentHeight - height) }
    function count(n) { return Number(n ?? 0).toLocaleString(Qt.locale(), "f", 0) }
    // When most of the time was played, in words
    function daytime() {
        const h = data_.hours ?? [], part = (a, b) => { let s = 0; for (let i = a; i < b; ++i) s += h[i % 24] ?? 0; return s }
        const parts = [[qsTr("in the morning"), part(5, 12)], [qsTr("in the afternoon"), part(12, 17)], [qsTr("in the evening"), part(17, 23)], [qsTr("at night"), part(23, 29)]]
        return parts.reduce((a, b) => b[1] > a[1] ? b : a)[0]
    }
    function what(g) { return [g.seconds > 0 ? Theme.duration(g.seconds) : "", g.achievements ? (g.achievements === 1 ? qsTr("1 achievement") : qsTr("%1 achievements").arg(g.achievements)) : ""].filter(t => t).join("  ·  ") || qsTr("played") }

    component Big: Rectangle {
        id: big
        property string icon
        property color accent
        property string value
        property string label
        property int lobes: 8
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.fillHeight: true
        implicitHeight: 168
        radius: Theme.radiusXL
        color: Theme.tint(accent, 0.12)
        ExpressiveShape {
            anchors { right: parent.right; rightMargin: 12; bottom: parent.bottom; bottomMargin: 12 }
            width: 72; height: 72
            color: Theme.tint(big.accent, 0.16)
            lobesA: big.lobes; depthA: 0.1
            Icon { anchors.centerIn: parent; path: big.icon; size: 32; color: Theme.tint(big.accent, 0.8) }
        }
        Column {
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.edge }
            spacing: 4
            Text { width: parent.width; text: big.value; color: big.accent; elide: Text.ElideRight; font { family: Theme.font; pixelSize: 34; weight: Font.DemiBold } }
            Text { width: parent.width - 50; text: big.label; color: Theme.textDim; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textBody } }
        }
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
            IconButton { visible: page.backButton; icon: Icons.back; tip: qsTr("Stats"); property bool atTop: true; onClicked: page.leave() }
            Text { text: qsTr("Year in review"); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textHeadline; weight: Font.Medium } }
            Item { Layout.fillWidth: true }
            Button { visible: !page.empty; icon: Icons.image; text: qsTr("As a picture…"); onClicked: page.picture(page.data_) }
            // Only years with something in them
            IconButton { icon: Icons.left; tip: qsTr("Earlier"); opacity: page.at > 0 ? 1 : 0.38; onClicked: if (page.at > 0) page.year = page.years[page.at - 1] }
            IconButton { icon: Icons.right; tip: qsTr("Later"); opacity: page.at < page.years.length - 1 ? 1 : 0.38; onClicked: if (page.at < page.years.length - 1) page.year = page.years[page.at + 1] }
        }

        // The game of the year, in front of its artwork
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 330
            radius: Theme.radiusXL
            color: Theme.surfaceHigh
            clip: true
            Image {
                id: art
                anchors.fill: parent
                readonly property string file: page.topGame.hero ?? ""
                source: file ? Theme.art(file, Theme.radiusXL) : ""
                sourceSize: Qt.size(1400, 420)
                asynchronous: true
                opacity: 0.75
            }
            Rectangle {
                anchors.fill: parent
                radius: parent.radius
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: Theme.tint(Theme.bg, 0.92) }
                    GradientStop { position: 0.55; color: Theme.tint(Theme.bg, 0.55) }
                    GradientStop { position: 1; color: Theme.tint(Theme.bg, 0.1) }
                }
            }
            Column {
                anchors { left: parent.left; leftMargin: 34; verticalCenter: parent.verticalCenter }
                width: Math.min(parent.width * 0.62, 640)
                spacing: 6
                Text { text: page.year; color: Theme.blue; font { family: Theme.font; pixelSize: 72; weight: Font.Bold } }
                Text {
                    width: parent.width
                    text: page.empty ? qsTr("Nothing is known about this year.")
                        : page.timed ? qsTr("%1 in %2 games").arg(Theme.duration(page.data_.seconds)).arg(page.data_.played)
                        : page.data_.played === 1 ? qsTr("1 game played") : qsTr("%1 games played").arg(page.data_.played)
                    color: Theme.text
                    wrapMode: Text.Wrap
                    font { family: Theme.font; pixelSize: 26; weight: Font.Medium }
                }
                Text {
                    width: parent.width
                    visible: !!page.best
                    text: !page.best ? "" : page.best.seconds > 0 ? qsTr("Most of all %1, for %2.").arg(page.best.name).arg(Theme.duration(page.best.seconds))
                        : page.best.achievements ? qsTr("Most of all %1, with %2 achievements.").arg(page.best.name).arg(page.best.achievements) : ""
                    color: Theme.textDim
                    wrapMode: Text.Wrap
                    font { family: Theme.font; pixelSize: Theme.textTitle }
                }
                Item { width: 1; height: 6 }
                Button { visible: !!page.best; kind: "filled"; icon: Icons.controller; text: qsTr("Open its page"); onClicked: page.openGame(page.best.id) }
            }
        }

        GridLayout {
            Layout.fillWidth: true
            visible: !page.empty
            columns: width > 820 ? 4 : 2
            columnSpacing: Theme.pad
            rowSpacing: Theme.pad
            Big { visible: (page.data_.achievements ?? 0) > 0; icon: Icons.trophy; accent: Theme.yellow; lobes: 9; value: page.count(page.data_.achievements); label: page.complete.length ? qsTr("achievements, and every one in %1").arg(page.complete.length === 1 ? page.complete[0].name : qsTr("%1 games").arg(page.complete.length)) : qsTr("achievements") }
            Big { visible: !!page.data_.busiest?.name; icon: Icons.calendar; accent: Theme.green; lobes: 10; value: page.data_.busiest?.name ?? ""; label: page.timed ? qsTr("was the busiest month, with %1").arg(Theme.duration(page.data_.busiest?.seconds ?? 0)) : qsTr("was the busiest month, with %1 achievements").arg(page.data_.busiest?.achievements ?? 0) }
            Big { visible: page.timed && !!page.data_.longest?.name; icon: Icons.clock; accent: Theme.purple; lobes: 7; value: Theme.duration(page.data_.longest?.seconds ?? 0); label: qsTr("at once, in %1").arg(page.data_.longest?.name ?? "") }
            Big { visible: page.timed && (page.data_.streak ?? 0) > 1; icon: Icons.playing; accent: Theme.orange; lobes: 12; value: qsTr("%1 days").arg(page.data_.streak ?? 0); label: qsTr("in a row, the longest streak") }
            Big { visible: page.timed && !!page.data_.weekday; icon: Icons.powerSleep; accent: Theme.cyan; lobes: 6; value: page.data_.weekday ?? ""; label: qsTr("was your day for games, mostly %1").arg(page.daytime()) }
            Big { visible: !!page.data_.rarest?.name; icon: Icons.star; accent: Theme.red; lobes: 8; value: qsTr("%1 %").arg(Number(page.data_.rarest?.rarity ?? 0).toLocaleString(Qt.locale(), "f", 1)); label: qsTr("of players have “%1” from %2, your rarest").arg(page.data_.rarest?.name ?? "").arg(page.data_.rarest?.game ?? "") }
        }

        Card {
            id: months
            Layout.fillWidth: true
            visible: !page.empty && (page.timed || page.data_.achievements > 0)
            title: qsTr("Through the year")
            subtitle: page.timed ? qsTr("Time played each month") : qsTr("Achievements each month")
            icon: Icons.chart
            accent: Theme.blue
            lobes: 12; hoverLobes: 9
            readonly property string by: page.timed ? "seconds" : "achievements"
            readonly property real peak: Math.max(1, ...(page.data_.months ?? []).map(m => m[by]))
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Repeater {
                    model: page.data_.months ?? []
                    Item {
                        id: month
                        required property var modelData
                        readonly property real amount: modelData[months.by]
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        implicitHeight: 190
                        Rectangle {
                            id: track
                            anchors { horizontalCenter: parent.horizontalCenter; bottom: name.top; bottomMargin: 8 }
                            width: Math.min(56, parent.width * 0.75)
                            height: month.amount > 0 ? Math.max(8, 126 * month.amount / months.peak) : 4
                            radius: Math.min(width / 2, height / 2, 14)
                            color: month.amount <= 0 ? Theme.surfaceHighest : month.amount === months.peak ? Theme.blue : Theme.tint(Theme.blue, 0.5)
                            opacity: month.modelData.future ? 0.45 : 1
                        }
                        Text { anchors { horizontalCenter: parent.horizontalCenter; bottom: track.top; bottomMargin: 5 } text: month.amount <= 0 ? "" : page.timed ? Theme.duration(month.amount) : month.amount; color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
                        Text { id: name; anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom } text: month.modelData.label; color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: !page.empty
            spacing: Theme.pad
            Card {
                Layout.fillWidth: true
                Layout.preferredWidth: 3
                Layout.alignment: Qt.AlignTop
                title: qsTr("Your games of %1").arg(page.year)
                icon: Icons.games
                accent: Theme.purple
                lobes: 8; hoverLobes: 10
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    Repeater {
                        model: page.games
                        Rectangle {
                            id: row
                            required property var modelData
                            required property int index
                            property bool navigable: true
                            activeFocusOnTab: true
                            readonly property bool current: activeFocus && Input.device !== "mouse"
                            Layout.fillWidth: true
                            implicitHeight: 64
                            radius: Theme.radiusMedium
                            color: current ? Theme.primaryContainer : area.containsMouse ? Theme.surfaceHigh : "transparent"
                            Keys.onReturnPressed: event => { if (!event.isAutoRepeat) page.openGame(modelData.id) }
                            Keys.onEnterPressed: page.openGame(modelData.id)
                            Text { id: place; anchors { left: parent.left; leftMargin: 6; verticalCenter: parent.verticalCenter } width: 34; horizontalAlignment: Text.AlignHCenter; text: row.index + 1; color: row.index === 0 ? Theme.purple : Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textTitle; weight: Font.DemiBold } }
                            Rectangle {
                                id: cover
                                readonly property string file: Library.get(row.modelData.id).cover ?? ""
                                anchors { left: place.right; leftMargin: 8; verticalCenter: parent.verticalCenter }
                                width: 34; height: 51; radius: 6
                                color: Theme.surfaceHighest
                                Image { anchors.fill: parent; source: cover.file ? Theme.art(cover.file, 6) : ""; sourceSize: Qt.size(68, 102); asynchronous: true }
                                Icon { anchors.centerIn: parent; visible: !cover.file; path: Icons.controller; size: 18; color: Theme.textMuted }
                            }
                            Column {
                                anchors { left: cover.right; leftMargin: 14; right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
                                spacing: 2
                                Text { width: parent.width; text: row.modelData.name; textFormat: Text.PlainText; color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                                Text { width: parent.width; text: page.what(row.modelData); color: row.current ? Theme.textDim : Theme.textMuted; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textSmall } }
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
                visible: (page.data_.tags ?? []).length > 0
                title: qsTr("What you're into")
                subtitle: page.timed ? qsTr("By time played") : qsTr("By number of games")
                icon: Icons.magic
                accent: Theme.cyan
                lobes: 6; hoverLobes: 8
                Repeater {
                    model: page.data_.tags ?? []
                    ColumnLayout {
                        id: tag
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        spacing: 8
                        RowLayout {
                            Layout.fillWidth: true
                            Text { Layout.fillWidth: true; text: tag.modelData.name; color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textBody } }
                            Text { text: qsTr("%1 %").arg(Math.round(tag.modelData.part * 100)); color: Theme.textDim; font { family: Theme.font; pixelSize: Theme.textBody } }
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: 8; radius: 4
                            color: Theme.surfaceHighest
                            Rectangle { width: Math.max(8, parent.width * tag.modelData.part); height: 8; radius: 4; color: tag.index === 0 ? Theme.cyan : Theme.tint(Theme.cyan, 0.55) }
                        }
                    }
                }
            }
        }
        Text {
            Layout.fillWidth: true
            text: (page.data_.begin ? qsTr("Hours are counted from %1, when Pelihalli came along.").arg(new Date(page.data_.begin * 1000).toLocaleDateString(Qt.locale(), Locale.LongFormat))
                   : !page.timed && !page.empty ? qsTr("Pelihalli wasn't there to count the hours of this year.") : "")
                + " " + qsTr("Games also count when they were last played in this year or gave an achievement in it. Hidden games are left out.")
            color: Theme.textMuted
            wrapMode: Text.Wrap
            font { family: Theme.font; pixelSize: Theme.textSmall }
        }
    }
}
