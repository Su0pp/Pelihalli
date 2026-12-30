import QtQuick

// A controller button and what it does, drawn the way the connected controller is marked.
Row {
    id: root
    property string button // "confirm", "back", "x", "y", "menu", "view", "shoulders", "triggers" or "trigger" (the right one)
    property string text
    readonly property var marks: ({
        xbox: { confirm: "A", back: "B", x: "X", y: "Y", menu: "☰", view: "⧉", shoulders: "LB RB", triggers: "LT RT", trigger: "RT" },
        playstation: { confirm: "✕", back: "○", x: "□", y: "△", menu: "☰", view: "Share", shoulders: "L1 R1", triggers: "L2 R2", trigger: "R2" },
        nintendo: { confirm: "A", back: "B", x: "X", y: "Y", menu: "+", view: "−", shoulders: "L R", triggers: "ZL ZR", trigger: "ZR" }
    })
    spacing: 8
    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        width: Math.max(26, mark.implicitWidth + 14)
        height: 26
        radius: 13
        color: Theme.surfaceHighest
        border { width: 1; color: Theme.outline }
        Text {
            id: mark
            anchors.centerIn: parent
            text: root.marks[Input.padStyle][root.button] ?? ""
            color: Theme.text
            font { family: Theme.font; pixelSize: Theme.textSmall; weight: Font.DemiBold }
        }
    }
    Text {
        anchors.verticalCenter: parent.verticalCenter
        text: root.text
        color: Theme.textDim
        font { family: Theme.font; pixelSize: Theme.textSmall }
    }
}
