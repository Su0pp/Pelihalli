import QtQuick

// The outline around whatever the keyboard or controller is on. Not shown with a mouse.
Rectangle {
    property Item target
    anchors { fill: parent; margins: -4 }
    radius: parent.radius !== undefined ? parent.radius + 4 : 12
    color: "transparent"
    border { width: 3; color: Theme.blue }
    visible: opacity > 0
    opacity: target && target.activeFocus && Input.device !== "mouse" ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 90 } }
}
