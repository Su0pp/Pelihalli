import QtQuick

// How a game ran with each Proton version and set of switches it was played with, the best first.
Flickable {
    id: root
    property var versus: ({ setups: [], common: [], verdict: "" })
    readonly property var setups: versus.setups ?? []
    readonly property real most: Math.max(1, ...setups.map(s => s.fps))
    contentHeight: column.height + 8
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    WheelScroll { flickable: root }
    function title(s) { return s.by || (s.with.length ? s.with[0] : qsTr("Without any changes")) }
    function rest(s) { return s.by ? s.with : s.with.slice(1) }

    Column {
        id: column
        x: 4; y: 4
        width: root.width - 8
        spacing: 12
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            text: root.setups.length === 0 ? (Library.performance.canMeasure ? qsTr("Nothing to compare yet. Play with “Frame rate while playing” on, in Settings under Overlay and recording, then try another Proton version or switch and play again. Each session counts for what it ran with.")
                                                                              : qsTr("There's nothing to compare, as MangoHud isn't installed. It measures the frame rate."))
                : root.setups.length === 1 ? qsTr("Only one way was played so far. Change the Proton version or a switch and play again to see which one runs better.")
                : root.versus.verdict === "best" ? qsTr("%1 ran best so far.").arg(root.rest(root.setups[0]).length ? qsTr("%1 with %2").arg(root.title(root.setups[0])).arg(root.rest(root.setups[0]).join(", ")) : root.title(root.setups[0]))
                : qsTr("The best ones are about the same.")
            color: root.setups.length > 1 ? Theme.text : Theme.textMuted
            font { family: Theme.font; pixelSize: root.setups.length > 1 ? Theme.textTitle : Theme.textBody; weight: root.setups.length > 1 ? Font.Medium : Font.Normal }
        }
        Repeater {
            model: root.setups.length
            Rectangle {
                id: card
                required property int index
                readonly property var it: root.setups[index] ?? ({ by: "", with: [], fps: 0, low: 0, seconds: 0, sessions: 0 })
                readonly property bool best: index === 0 && root.versus.verdict === "best"
                property bool navigable: true // so a controller can scroll
                activeFocusOnTab: true
                width: column.width
                height: words.height + 36
                radius: Theme.radiusLarge
                color: Theme.surfaceHighest
                border { width: best ? 1 : 0; color: Theme.green }
                FocusRing { target: card }
                Column {
                    id: words
                    anchors { left: parent.left; right: parent.right; margins: 20; verticalCenter: parent.verticalCenter }
                    spacing: 8
                    Item {
                        width: parent.width
                        height: name.height
                        Text { id: name; width: parent.width - numbers.width - 16; elide: Text.ElideRight; text: root.title(card.it); textFormat: Text.PlainText; color: Theme.text; font { family: Theme.font; pixelSize: Theme.textBody + 1; weight: Font.Medium } }
                        Row {
                            id: numbers
                            anchors { right: parent.right; verticalCenter: name.verticalCenter }
                            spacing: 18
                            Text { text: qsTr("%1 fps").arg(card.it.fps); color: card.best ? Theme.green : Theme.text; font { family: Theme.font; pixelSize: Theme.textBody + 1; weight: Font.DemiBold; features: ({ "tnum": 1 }) } }
                            Text { text: qsTr("slowest %1").arg(card.it.low); color: Theme.textDim; font { family: Theme.font; pixelSize: Theme.textBody; features: ({ "tnum": 1 }) } }
                            Text { visible: card.it.gpuTemp !== undefined; text: qsTr("%1 °C").arg(card.it.gpuTemp ?? 0); color: Theme.textDim; font { family: Theme.font; pixelSize: Theme.textBody; features: ({ "tnum": 1 }) } }
                        }
                    }
                    Text { width: parent.width; visible: text !== ""; wrapMode: Text.Wrap; text: root.rest(card.it).join("  ·  "); textFormat: Text.PlainText; color: Theme.textDim; font { family: Theme.font; pixelSize: Theme.textSmall } }
                    // The average, and the slow moments within it
                    Rectangle {
                        width: parent.width; height: 8; radius: 4
                        color: Theme.surface
                        Rectangle { width: parent.width * card.it.fps / root.most; height: parent.height; radius: 4; color: Theme.tint(card.best ? Theme.green : Theme.blue, 0.4) }
                        Rectangle { width: parent.width * Math.min(card.it.low, card.it.fps) / root.most; height: parent.height; radius: 4; color: card.best ? Theme.green : Theme.blue }
                    }
                    Text { text: (card.it.sessions === 1 ? qsTr("1 session") : qsTr("%1 sessions").arg(card.it.sessions)) + "  ·  " + Theme.duration(card.it.seconds); color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
                }
            }
        }
        Text { width: parent.width; visible: (root.versus.common ?? []).length > 0 && root.setups.length > 1; wrapMode: Text.Wrap; text: qsTr("The same for all: %1").arg((root.versus.common ?? []).join(", ")); textFormat: Text.PlainText; color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
        Text { width: parent.width; visible: root.setups.length > 0; wrapMode: Text.Wrap; text: qsTr("Places in a game differ a lot, and so do its own graphics settings, which can't be seen from here. Play the same part for a fair comparison."); color: Theme.textFaint; font { family: Theme.font; pixelSize: Theme.textSmall } }
    }
}
