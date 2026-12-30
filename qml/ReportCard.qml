import QtQuick

// How the last session of a game went, in short.
Rectangle {
    id: card
    property string gameId
    readonly property var all: gameId === "" ? [] : Library.reports.of(gameId, Library.reports.revision)
    readonly property var last: all[0] ?? ({})
    signal opened()
    property bool navigable: true
    activeFocusOnTab: true
    visible: all.length > 0
    implicitHeight: body.implicitHeight + 44
    radius: Theme.radiusXL
    color: area.containsMouse ? Theme.surfaceHigh : Theme.surface
    border { width: 1; color: Theme.outlineDim }
    FocusRing { target: card }
    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) card.opened() }
    Keys.onEnterPressed: card.opened()
    Keys.onSpacePressed: event => { if (!event.isAutoRepeat) card.opened() }
    Column {
        id: body
        x: 24; y: 22
        width: parent.width - 48
        spacing: 16
        Item {
            width: parent.width
            height: title.height
            Text { id: title; text: qsTr("Last session"); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textTitle; weight: Font.Medium } }
            Text { anchors { left: title.right; leftMargin: 14; baseline: title.baseline } text: Theme.moment(card.last.started ?? 0) + "  ·  " + Theme.duration(card.last.seconds ?? 0); color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
            Text { anchors { right: parent.right; baseline: title.baseline } visible: card.all.length > 1; text: qsTr("%1 sessions").arg(card.all.length); color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
        }
        ReportNumbers { width: parent.width; report: card.last; short_: true }
    }
    MouseArea { id: area; anchors.fill: parent; hoverEnabled: Input.device === "mouse"; cursorShape: Qt.PointingHandCursor; onClicked: card.opened() }
}
