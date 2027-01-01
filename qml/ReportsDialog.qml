import QtQuick

// The sessions of a game: how each went, next to the others.
Dialog {
    id: root
    property string gameId
    property string token
    readonly property var all: gameId === "" ? [] : Library.reports.of(gameId, Library.reports.revision)
    readonly property int at: Math.max(0, all.findIndex(r => r.token === token))
    readonly property var report: all[at] ?? ({})
    readonly property var points: report.points ?? ({})
    width: 920
    title: qsTr("Sessions of %1").arg(gameId === "" ? "" : Library.get(gameId, Library.revision).name ?? "")
    property string view: "sessions"
    readonly property var versus: gameId === "" ? ({ setups: [], common: [], verdict: "" }) : Library.reports.compare(gameId, Library.reports.revision)
    readonly property var ran: report.setup ?? ({ by: "", with: [] })
    function show(id) { view = "sessions"; gameId = id; token = ""; scroller.contentY = 0; list.contentY = 0; open() }

    Segmented {
        options: [{ label: qsTr("Sessions"), value: "sessions" }, { label: qsTr("Settings compared"), value: "compare" }]
        current: root.view
        onPicked: v => root.view = v
    }
    SetupsCompared {
        visible: root.view === "compare"
        width: parent.width
        height: Math.min(500, root.maxHeight - 230)
        versus: root.versus
    }
    Item {
        visible: root.view === "sessions"
        width: parent.width
        height: Math.min(500, root.maxHeight - 230)
        Flickable {
            id: list
            width: 224
            height: parent.height
            contentHeight: rows.implicitHeight + 8
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            WheelScroll { flickable: list }
            Column {
                id: rows
                x: 4; y: 4
                width: parent.width - 12
                spacing: 4
                Repeater {
                    model: root.all.length
                    Rectangle {
                        id: row
                        required property int index
                        readonly property var it: root.all[index] ?? ({})
                        readonly property bool chosen: index === root.at
                        property bool navigable: true
                        activeFocusOnTab: true
                        function pick() { root.token = it.token; scroller.contentY = 0 }
                        width: rows.width
                        height: 56
                        radius: Theme.radiusLarge
                        color: chosen ? Theme.primaryContainer : over.containsMouse ? Theme.surfaceHighest : "transparent"
                        FocusRing { target: row }
                        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) pick() }
                        Keys.onEnterPressed: pick()
                        Keys.onSpacePressed: event => { if (!event.isAutoRepeat) pick() }
                        Column {
                            anchors { left: parent.left; leftMargin: 14; right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                            spacing: 1
                            Text { width: parent.width; elide: Text.ElideRight; text: Theme.moment(row.it.started ?? 0); color: row.chosen ? Theme.primaryContainerText : Theme.text; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                            Text { width: parent.width; elide: Text.ElideRight; text: Theme.duration(row.it.seconds ?? 0) + (row.it.fps ? "  ·  " + qsTr("%1 fps").arg(row.it.fps) : ""); color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
                        }
                        MouseArea { id: over; anchors.fill: parent; hoverEnabled: Input.device === "mouse"; cursorShape: Qt.PointingHandCursor; onClicked: row.pick() }
                    }
                }
            }
        }
        Flickable {
            id: scroller
            anchors { left: list.right; leftMargin: 20; right: parent.right; top: parent.top; bottom: parent.bottom }
            contentHeight: details.implicitHeight + 8
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            WheelScroll { flickable: scroller }
            Column {
                id: details
                y: 4
                width: parent.width - 8
                spacing: 18
                ReportNumbers { width: parent.width; report: root.report; others: root.all.filter((r, i) => i !== root.at) }
                Text { visible: text !== ""; width: parent.width; wrapMode: Text.Wrap; text: (root.ran.by ? [root.ran.by] : []).concat(root.ran.with ?? []).join("  ·  "); color: Theme.textDim; font { family: Theme.font; pixelSize: Theme.textSmall } }
                Text { visible: root.all.length > 1; width: parent.width; wrapMode: Text.Wrap; text: qsTr("The small numbers compare it with the average of the other sessions."); color: Theme.textFaint; font { family: Theme.font; pixelSize: Theme.textSmall } }
                Text { visible: rate.visible; text: qsTr("Frames a second"); color: Theme.textDim; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                LineChart { id: rate; width: parent.width; fromZero: true; seconds: root.report.seconds ?? 0; lines: root.points.fps ? [{ name: "", color: Theme.blue, points: root.points.fps }] : [] }
                Text { visible: heat.visible; text: qsTr("Temperatures"); color: Theme.textDim; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                LineChart {
                    id: heat
                    width: parent.width
                    unit: "°"
                    seconds: root.report.seconds ?? 0
                    lines: [{ name: qsTr("Processor"), color: Theme.orange, points: root.points.cpuTemp ?? [] }, { name: qsTr("Graphics"), color: Theme.purple, points: root.points.gpuTemp ?? [] }].filter(l => l.points.length > 1)
                }
                Text {
                    width: parent.width
                    visible: root.report.fps === undefined
                    wrapMode: Text.Wrap
                    text: Library.performance.canMeasure ? qsTr("There's no frame rate for this session. It's written down when “Frame rate while playing” is on, in Settings under Overlay and recording.")
                                                         : qsTr("There's no frame rate, as MangoHud isn't installed.")
                    color: Theme.textMuted
                    font { family: Theme.font; pixelSize: Theme.textSmall }
                }
            }
        }
    }
    Item {
        width: parent.width
        height: done.height
        Button { visible: root.all.length > 0 && root.view === "sessions"; kind: "text"; icon: Icons.trash; text: qsTr("Delete this report"); onClicked: { const last = root.all.length === 1; Library.reports.remove(root.gameId, root.report.token); root.token = ""; if (last) root.close() } }
        Button { id: done; anchors.right: parent.right; kind: "filled"; text: qsTr("Done"); onClicked: root.close() }
    }
}
