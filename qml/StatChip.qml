import QtQuick

// A small pill with an icon, a label and a value.
Rectangle {
    property string icon
    property string label
    property string value
    implicitWidth: row.implicitWidth + 32
    implicitHeight: 40
    radius: height / 2
    color: Theme.surfaceHigh
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 8
        Icon { anchors.verticalCenter: parent.verticalCenter; path: icon; size: 18; color: Theme.textMuted }
        Text { anchors.verticalCenter: parent.verticalCenter; text: label; color: Theme.textMuted; font { family: Theme.font; pixelSize: Theme.textSmall } }
        Text { anchors.verticalCenter: parent.verticalCenter; text: value; color: Theme.text; font { family: Theme.font; pixelSize: Theme.textSmall; weight: Font.DemiBold } }
    }
}
