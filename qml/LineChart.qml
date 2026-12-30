import QtQuick

// Lines over the time of a session, all with the same height and scale.
Rectangle {
    id: chart
    property var lines: []   // [{ name, color, points }]
    property string unit
    property real seconds: 0
    property bool fromZero: false
    readonly property var all: lines.reduce((a, l) => a.concat(l.points), [])
    readonly property real top_: { const m = Math.max(...all); return Math.ceil(m / 10) * 10 }
    readonly property real bottom_: fromZero ? 0 : Math.max(0, Math.floor(Math.min(...all) / 10) * 10 - 10)
    readonly property real side: 40
    implicitHeight: 200
    radius: Theme.radiusLarge
    color: Theme.surfaceHighest
    visible: all.length > 1
    // So that a controller can bring it into view
    property bool navigable: true
    activeFocusOnTab: true
    FocusRing { target: chart }

    component Label: Text { color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
    Item {
        id: area
        anchors { fill: parent; margins: 16 }
        Row {
            anchors { right: parent.right; top: parent.top }
            spacing: 16
            visible: chart.lines.length > 1
            Repeater {
                model: chart.lines.length
                Row {
                    required property int index
                    readonly property var line: chart.lines[index] ?? ({ name: "", color: Theme.blue })
                    spacing: 6
                    Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 14; height: 4; radius: 2; color: parent.line.color }
                    Label { text: parent.line.name }
                }
            }
        }
        Repeater {
            model: 3
            Item {
                required property int index
                x: 0; y: plot.y + plot.height * index / 2
                width: area.width
                Rectangle { x: chart.side; width: area.width - chart.side; height: 1; color: Theme.outline }
                Label { width: chart.side - 10; y: -height / 2; horizontalAlignment: Text.AlignRight; text: Math.round(chart.top_ - (chart.top_ - chart.bottom_) * parent.index / 2) + chart.unit }
            }
        }
        Canvas {
            id: plot
            anchors { fill: parent; leftMargin: chart.side; topMargin: 26; bottomMargin: 26 }
            readonly property var watched: [chart.lines, chart.top_, chart.bottom_, width, height]
            onWatchedChanged: requestPaint()
            onPaint: {
                const c = getContext("2d"), high = Math.max(1, chart.top_ - chart.bottom_)
                c.reset()
                c.lineJoin = "round"
                c.lineWidth = 2
                for (const l of chart.lines) {
                    const n = l.points.length
                    if (n < 2) continue
                    const x = i => width * i / (n - 1), y = v => height * (1 - (v - chart.bottom_) / high)
                    c.beginPath()
                    c.moveTo(0, y(l.points[0]))
                    for (let i = 1; i < n; ++i) c.lineTo(x(i), y(l.points[i]))
                    c.strokeStyle = l.color
                    c.stroke()
                    if (chart.lines.length > 1) continue
                    c.lineTo(width, height)
                    c.lineTo(0, height)
                    c.closePath()
                    c.fillStyle = Theme.tint(l.color, 0.12)
                    c.fill()
                }
            }
        }
        Label { x: chart.side; anchors.bottom: parent.bottom; text: qsTr("Start") }
        Label { anchors { right: parent.right; bottom: parent.bottom } text: Theme.duration(chart.seconds) }
    }
}
