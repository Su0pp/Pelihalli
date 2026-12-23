import QtQuick
import QtQuick.Layouts

// A label with an optional explanation on the left and a control on the right.
RowLayout {
    id: root
    property string icon
    property string title
    property string description
    default property alias control: slot.data

    Layout.fillWidth: true
    spacing: 14

    Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 2; visible: root.icon !== ""; path: root.icon; size: 20; color: Theme.textMuted }
    ColumnLayout {
        Layout.fillWidth: true
        spacing: 2
        Text {
            Layout.fillWidth: true
            text: root.title
            color: Theme.text
            wrapMode: Text.Wrap
            font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium }
        }
        Text {
            Layout.fillWidth: true
            visible: text !== ""
            text: root.description
            color: Theme.textMuted
            wrapMode: Text.Wrap
            font { family: Theme.font; pixelSize: Theme.textSmall }
        }
    }
    Item {
        id: slot
        Layout.alignment: Qt.AlignVCenter
        implicitWidth: childrenRect.width
        implicitHeight: childrenRect.height
    }
}
