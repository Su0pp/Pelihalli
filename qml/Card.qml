import QtQuick
import QtQuick.Layouts

// A rounded overview card: a cookie-shaped badge, a title, an optional big value on the right,
// and whatever goes in the body. On hover the badge turns and morphs a little.
Rectangle {
    id: root
    property string title
    property string subtitle
    property string icon
    property color accent: Theme.blue
    property int lobes: 8
    property int hoverLobes: lobes
    property string value
    property string unit
    property string caption
    property color captionColor: Theme.textMuted
    default property alias content: body.data

    radius: Theme.radiusXL
    color: Theme.surface
    border.width: 1
    border.color: hover.hovered ? Theme.outline : Theme.outlineDim
    Behavior on border.color { ColorAnimation { duration: Theme.medium } }

    implicitHeight: Theme.edge + header.height + (body.implicitHeight > 0 ? Theme.pad + body.implicitHeight : 0) + Theme.edge

    HoverHandler { id: hover }

    Item {
        id: header
        anchors { top: parent.top; left: parent.left; right: parent.right; margins: Theme.edge }
        height: 52

        ExpressiveShape {
            id: badge
            width: 52; height: 52
            color: Theme.tint(root.accent, 0.16)
            lobesA: root.lobes; depthA: 0.09
            lobesB: root.hoverLobes; depthB: 0.12
            morph: hover.hovered ? 1 : 0
            spin: hover.hovered ? 360 / root.lobes / 2 : 0
            Behavior on morph { NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springDefault } }
            Behavior on spin { NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springDefault } }
            Icon { anchors.centerIn: parent; path: root.icon; size: 24; color: root.accent }
        }

        Column {
            anchors { left: badge.right; leftMargin: 14; right: valueBox.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
            spacing: 2
            Text {
                width: parent.width
                text: root.title
                color: Theme.text
                font { family: Theme.font; pixelSize: Theme.textTitle; weight: Font.Medium }
                elide: Text.ElideRight
            }
            Text {
                width: parent.width
                visible: text !== ""
                text: root.subtitle
                color: Theme.textMuted
                font { family: Theme.font; pixelSize: Theme.textSmall }
                elide: Text.ElideRight
            }
        }

        Column {
            id: valueBox
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            visible: root.value !== ""
            width: visible ? implicitWidth : 0
            spacing: -2
            Row {
                anchors.right: parent.right
                spacing: 3
                Text {
                    text: root.value
                    color: Theme.text
                    font { family: Theme.font; pixelSize: Theme.textDisplay; weight: Font.Medium }
                }
                Text {
                    anchors.baseline: parent.children[0].baseline
                    text: root.unit
                    color: Theme.textMuted
                    font { family: Theme.font; pixelSize: Theme.textTitle; weight: Font.Medium }
                }
            }
            Text {
                anchors.right: parent.right
                visible: text !== ""
                text: root.caption
                color: root.captionColor
                font { family: Theme.font; pixelSize: Theme.textSmall }
            }
        }
    }

    ColumnLayout {
        id: body
        anchors { top: header.bottom; topMargin: Theme.pad; left: parent.left; right: parent.right; bottom: parent.bottom; margins: Theme.edge }
        spacing: 14
    }
}
