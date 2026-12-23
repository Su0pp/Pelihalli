import QtQuick

// Connected button group; the chosen option sits on a container that springs
// across and squares its corners while it moves.
Rectangle {
    id: root
    // [{ label, value }]
    property var options: []
    property var current
    signal picked(var value)

    readonly property int index: {
        for (let i = 0; i < options.length; ++i)
            if (options[i].value === current) return i
        return -1
    }

    implicitWidth: row.implicitWidth + 8
    implicitHeight: 40
    radius: height / 2
    color: Theme.surfaceHigh

    Rectangle {
        id: indicator
        // rep.count makes this look again once the buttons exist
        readonly property Item target: root.index >= 0 && rep.count > root.index ? rep.itemAt(root.index) : null
        visible: target !== null
        x: target ? row.x + target.x : 0
        y: 4
        width: target ? target.width : 0
        height: root.height - 8
        radius: moving.running ? Theme.radiusMedium : height / 2
        color: Theme.primaryContainer
        Behavior on x { NumberAnimation { id: moving; duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springDefault } }
        Behavior on width { NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springDefault } }
        Behavior on radius { NumberAnimation { duration: Theme.medium } }
    }

    Row {
        id: row
        anchors.centerIn: parent
        Repeater {
            id: rep
            model: root.options
            Item {
                id: option
                // Each option takes the focus by itself, so passing over them changes nothing
                property bool navigable: true
                activeFocusOnTab: true
                Keys.onReturnPressed: event => { if (!event.isAutoRepeat) root.picked(modelData.value) }
                Keys.onEnterPressed: root.picked(modelData.value)
                Keys.onSpacePressed: root.picked(modelData.value)
                width: label.implicitWidth + 28
                height: root.height - 8
                FocusRing { target: option; radius: height / 2; anchors.margins: -3 }
                Rectangle {
                    anchors.fill: parent
                    radius: height / 2
                    color: Theme.text
                    opacity: ma.pressed ? 0.12 : ma.containsMouse && index !== root.index ? 0.06 : 0
                }
                Text {
                    id: label
                    anchors.centerIn: parent
                    text: modelData.label
                    color: index === root.index ? Theme.primaryContainerText : Theme.textDim
                    font { family: Theme.font; pixelSize: Theme.textSmall; weight: Font.Medium }
                    Behavior on color { ColorAnimation { duration: Theme.medium } }
                }
                MouseArea {
                    id: ma
                    anchors.fill: parent
                    hoverEnabled: Input.device === "mouse"
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.picked(modelData.value)
                }
            }
        }
    }
}
