import QtQuick

// What a game needs, next to what this computer has.
Rectangle {
    id: specsCard
    property var needs: ({}) // of Library.online.info()
    property bool runsNatively     // it runs without Proton here
    property bool installed
    readonly property var systems: ["linux", "windows"].filter(s => needs[s] !== undefined)
    property string chosen
    readonly property string system: systems.includes(chosen) ? chosen : systems.length > 1 ? (runsNatively ? "linux" : "windows") : systems[0] ?? ""
    readonly property var rows: system === "" ? [] : Library.specs.table(needs[system], Library.specs.computer, installed)
    readonly property bool two: rows.some(r => r.minimum) && rows.some(r => r.recommended)
    readonly property real first: width < 640 ? 84 : 110
    readonly property real wide: (width - 48 - first - (two ? 3 : 2) * 20) / (two ? 3 : 2)
    // As a whole, so that a controller brings all of it into view
    property bool navigable: true
    activeFocusOnTab: true
    function other() { if (systems.length > 1) chosen = system === "linux" ? "windows" : "linux" }
    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) other() }
    Keys.onEnterPressed: other()
    Keys.onSpacePressed: event => { if (!event.isAutoRepeat) other() }

    onHeightChanged: if (activeFocus) Qt.callLater(() => Nav.first(specsCard)) // the other system's list is longer
    visible: rows.length > 0
    onNeedsChanged: if ((rows?.length ?? 0) > 0) Library.specs.look()
    onVisibleChanged: if (visible) Library.specs.look()
    implicitHeight: all.height + 44
    radius: Theme.radiusXL
    color: Theme.surface
    border { width: 1; color: Theme.outlineDim }
    FocusRing { target: specsCard }

    component Cell: Text {
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        lineHeight: 1.15
        color: Theme.textDim
        font { family: Theme.font; pixelSize: Theme.textSmall }
    }
    Column {
        id: all
        x: 24; y: 22
        width: parent.width - 48
        spacing: 12
        Item {
            width: parent.width
            height: 40
            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("System requirements"); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textTitle; weight: Font.Medium } }
            Segmented {
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                visible: specsCard.systems.length > 1
                options: [{ label: "Linux", value: "linux" }, { label: "Windows", value: "windows" }]
                current: specsCard.system
                onPicked: v => specsCard.chosen = v
            }
        }
        Row {
            spacing: 20
            Item { width: specsCard.first; height: 1 }
            Repeater {
                model: specsCard.two ? [qsTr("Minimum"), qsTr("Recommended"), qsTr("This computer")] : [specsCard.rows.some(r => r.recommended) ? qsTr("Recommended") : qsTr("Minimum"), qsTr("This computer")]
                Cell { required property string modelData; width: specsCard.wide; text: modelData; color: Theme.textMuted; font.weight: Font.Medium }
            }
        }
        Repeater {
            model: specsCard.rows.length
            Row {
                id: line
                required property int index
                readonly property var row: specsCard.rows[index] ?? ({})
                spacing: 20
                Cell { width: specsCard.first; text: line.row.label ?? ""; color: Theme.textMuted }
                Cell { visible: specsCard.two || !!line.row.minimum; width: specsCard.wide; text: line.row.minimum ?? "" }
                Cell { visible: specsCard.two || !line.row.minimum; width: specsCard.wide; text: line.row.recommended ?? "" }
                Row {
                    width: specsCard.wide
                    spacing: 6
                    Icon {
                        id: mark
                        visible: !!line.row.state
                        path: line.row.state === "short" ? Icons.warning : Icons.check
                        size: 16
                        color: line.row.state === "short" ? Theme.orange : line.row.state === "minimum" ? Theme.yellow : Theme.green
                    }
                    Cell { width: parent.width - (mark.visible ? 22 : 0); text: line.row.own ?? ""; color: line.row.state === "short" ? Theme.orange : Theme.text }
                }
            }
        }
        Cell {
            width: parent.width
            visible: specsCard.system === "windows"
            text: qsTr("From Steam's store, for Windows. With Proton a game can need a little more.")
            color: Theme.textFaint
        }
    }
}
