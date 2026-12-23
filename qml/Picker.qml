import QtQuick

// A button that shows the current choice and opens a menu of the others.
Item {
    id: root
    property var options: [] // [{ label, value }]
    property var current
    signal picked(var value)
    readonly property string label: {
        for (const o of options) if (o.value === current) return o.label
        return ""
    }
    implicitWidth: button.implicitWidth
    implicitHeight: button.implicitHeight

    Button {
        id: button
        text: root.label
        icon: Icons.chevronDown
        onClicked: menu.openAt(button, 0, button.height + 6)
    }
    ContextMenu {
        id: menu
        width: 320
        items: root.options.map((o, i) => ({ text: o.label, action: String(i), icon: o.value === root.current ? Icons.check : "" }))
        onTriggered: i => root.picked(root.options[Number(i)].value)
    }
}
