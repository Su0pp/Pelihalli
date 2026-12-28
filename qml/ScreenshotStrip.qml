import QtQuick

// A game's screenshots next to each other.
Flickable {
    id: strip
    property var shots: []
    property real side // room at both ends
    signal chosen(int index)
    implicitHeight: 180
    height: 180
    visible: shots.length > 0
    contentWidth: shotRow.width + 2 * side
    boundsBehavior: Flickable.StopAtBounds
    Row {
        id: shotRow
        x: strip.side
        y: 6
        spacing: 14
        Repeater {
            model: strip.shots
            Item {
                id: shot
                required property var modelData
                required property int index
                property bool navigable: true
                width: 296
                height: 166
                Keys.onReturnPressed: event => { if (!event.isAutoRepeat) strip.chosen(index) }
                Keys.onEnterPressed: strip.chosen(index)
                NetImage { anchors.fill: parent; source: shot.modelData.thumb; FocusRing { target: shot }
                    Rectangle { anchors.centerIn: parent; width: 44; height: 44; radius: 22; color: Theme.tint(Theme.bgDark, 0.75); visible: !!shot.modelData.video; Icon { anchors.centerIn: parent; path: Icons.play; size: 22; color: Theme.text } }
                }
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: strip.chosen(shot.index) }
            }
        }
    }
}
