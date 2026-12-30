import QtQuick

// The numbers of a session, each with how it compares to the others of the game when there are any.
Flow {
    id: root
    property var report: ({})
    property var others: []
    property bool short_: false
    spacing: short_ ? 32 : 12

    function usual(key) {
        const v = others.map(r => r[key]).filter(x => x !== undefined)
        return v.length ? v.reduce((a, b) => a + b, 0) / v.length : NaN
    }
    function gb(v) { return Number(v).toLocaleString(Qt.locale(), "f", 1) }
    // more: whether more of it is better (1), worse (-1) or neither (0)
    readonly property var numbers: {
        const known = everything.filter(n => report[n.key] !== undefined), few = known.filter(n => !n.long)
        return short_ && few.length > 2 ? few : known
    }
    readonly property var everything: [
        { key: "fps", label: qsTr("Frames a second"), unit: "", more: 1 },
        { key: "low", label: qsTr("Slowest 1 %"), unit: "", more: 1 },
        { key: "cpuTemp", label: qsTr("Hottest processor"), unit: " °C", more: -1 },
        { key: "gpuTemp", label: qsTr("Hottest graphics"), unit: " °C", more: -1 },
        { key: "cpu", label: qsTr("Processor in use"), unit: " %", more: 0, long: true },
        { key: "gpu", label: qsTr("Graphics in use"), unit: " %", more: 0, long: true },
        { key: "memory", label: qsTr("Most memory"), unit: " GB", more: 0, long: true, of: "memoryTotal" },
        { key: "vram", label: qsTr("Most video memory"), unit: " GB", more: 0, of: "vramTotal" }
    ]

    Repeater {
        model: root.numbers.length
        Rectangle {
            id: tile
            required property int index
            readonly property var it: root.numbers[index] ?? ({ key: "", label: "", unit: "" })
            readonly property var value: root.report[it.key] ?? 0
            readonly property real change: value - root.usual(it.key)
            width: root.short_ ? words.implicitWidth : Math.max(140, words.implicitWidth + 32)
            height: words.implicitHeight + (root.short_ ? 0 : 24)
            radius: Theme.radiusLarge
            color: root.short_ ? "transparent" : Theme.surfaceHighest
            Column {
                id: words
                x: root.short_ ? 0 : 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Row {
                    spacing: 8
                    Text { id: big; text: (tile.it.of ? root.gb(tile.value) : Math.round(tile.value)) + tile.it.unit; color: Theme.text; font { family: Theme.font; pixelSize: 22; weight: Font.DemiBold } }
                    Text {
                        anchors.baseline: big.baseline
                        visible: tile.it.more !== 0 && !isNaN(tile.change) && Math.round(tile.change) !== 0
                        text: (tile.change > 0 ? "+" : "−") + Math.abs(Math.round(tile.change))
                        color: tile.change * tile.it.more > 0 ? Theme.green : Theme.orange
                        font { family: Theme.font; pixelSize: Theme.textSmall; weight: Font.Medium }
                    }
                }
                Text { text: tile.it.label + (tile.it.of && !root.short_ && root.report[tile.it.of] ? qsTr(", of %1").arg(root.gb(root.report[tile.it.of])) : ""); color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
            }
        }
    }
}
