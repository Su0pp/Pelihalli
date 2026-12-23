import QtQuick
import QtQuick.Shapes

// A drawing of a controller for setting one up. `target` is the button being asked for,
// `done` the ones already set and `pressed` the ones held now, all by their SDL names.
Item {
    id: root
    property string target
    property var done: []
    property var pressed: []
    implicitWidth: 520
    implicitHeight: 316

    // PlayStation controllers have the d-pad and left stick the other way around
    readonly property bool swapped: Input.padStyle === "playstation"
    readonly property point leftUpper: Qt.point(142, 132)
    readonly property point leftLower: Qt.point(196, 208)
    readonly property point pad: swapped ? leftUpper : leftLower
    readonly property point stick: swapped ? leftLower : leftUpper

    readonly property real scaling: Math.min(width / 520, height / 316)

    component Part: Rectangle {
        id: part
        property string key
        property string label
        property string arrow // "right" or "down": which way a stick should be pushed
        property var also: [] // other names that light this up
        readonly property var names: [key].concat(also)
        readonly property bool wanted: names.includes(root.target)
        readonly property bool held: names.some(n => root.pressed.includes(n))
        readonly property bool set: names.some(n => root.done.includes(n))
        radius: Math.min(width, height) / 2
        color: held ? Theme.green : wanted ? Theme.blue : set ? Theme.primaryContainer : Theme.surfaceHighest
        border { width: 1.5; color: held || wanted ? "transparent" : Theme.outline }
        Behavior on color { ColorAnimation { duration: Theme.fast } }
        Rectangle {
            anchors { fill: parent; margins: -6 }
            radius: parent.radius + 6
            color: "transparent"
            border { width: 3; color: Theme.blue }
            visible: part.wanted
            SequentialAnimation on opacity {
                running: part.wanted
                loops: Animation.Infinite
                NumberAnimation { from: 1; to: 0.15; duration: 600; easing.type: Easing.InOutSine }
                NumberAnimation { from: 0.15; to: 1; duration: 600; easing.type: Easing.InOutSine }
            }
        }
        Text {
            anchors.centerIn: parent
            text: part.wanted && root.target.endsWith("x") && root.target.length > 1 ? "→" : part.wanted && root.target.endsWith("y") && root.target.length > 1 ? "↓" : part.label
            color: part.held || part.wanted ? Theme.primaryText : part.set ? Theme.primaryContainerText : Theme.textDim
            font { family: Theme.font; pixelSize: Math.min(15, part.height * 0.5); weight: Font.DemiBold }
        }
    }

    Item {
        width: 520
        height: 316
        anchors.centerIn: parent
        scale: root.scaling

        Part { key: "lefttrigger"; x: 104; y: 4; width: 76; height: 28; label: Input.padStyle === "playstation" ? "L2" : Input.padStyle === "nintendo" ? "ZL" : "LT" }
        Part { key: "righttrigger"; x: 340; y: 4; width: 76; height: 28; label: Input.padStyle === "playstation" ? "R2" : Input.padStyle === "nintendo" ? "ZR" : "RT" }
        Part { key: "leftshoulder"; x: 92; y: 40; width: 100; height: 24; label: Input.padStyle === "playstation" ? "L1" : Input.padStyle === "nintendo" ? "L" : "LB" }
        Part { key: "rightshoulder"; x: 328; y: 40; width: 100; height: 24; label: Input.padStyle === "playstation" ? "R1" : Input.padStyle === "nintendo" ? "R" : "RB" }

        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                fillColor: Theme.surface
                strokeColor: Theme.outline
                strokeWidth: 2
                joinStyle: ShapePath.RoundJoin
                PathSvg { path: "M150 74 C112 74 84 96 72 136 L44 236 C34 278 52 306 82 306 C112 306 128 284 148 262 C160 250 172 248 188 248 L332 248 C348 248 360 250 372 262 C392 284 408 306 438 306 C468 306 486 278 476 236 L448 136 C436 96 408 74 370 74 Z" }
            }
        }

        // Stick
        Part { key: "leftstick"; also: ["leftx", "lefty"]; x: root.stick.x - 27; y: root.stick.y - 27; width: 54; height: 54; label: "L" }
        Part { key: "rightstick"; also: ["rightx", "righty"]; x: 324 - 27; y: 208 - 27; width: 54; height: 54; label: "R" }

        // D-pad
        Part { key: "dpup"; x: root.pad.x - 11; y: root.pad.y - 35; width: 22; height: 24; radius: 7 }
        Part { key: "dpdown"; x: root.pad.x - 11; y: root.pad.y + 11; width: 22; height: 24; radius: 7 }
        Part { key: "dpleft"; x: root.pad.x - 35; y: root.pad.y - 11; width: 24; height: 22; radius: 7 }
        Part { key: "dpright"; x: root.pad.x + 11; y: root.pad.y - 11; width: 24; height: 22; radius: 7 }

        // Face buttons, by position
        Part { key: "a"; x: 378 - 15; y: 132 + 17; width: 30; height: 30; label: Theme.padGlyph("a") }
        Part { key: "b"; x: 378 + 17; y: 132 - 15; width: 30; height: 30; label: Theme.padGlyph("b") }
        Part { key: "x"; x: 378 - 47; y: 132 - 15; width: 30; height: 30; label: Theme.padGlyph("x") }
        Part { key: "y"; x: 378 - 15; y: 132 - 47; width: 30; height: 30; label: Theme.padGlyph("y") }

        Part { key: "back"; x: 214; y: 122; width: 26; height: 18 }
        Part { key: "start"; x: 280; y: 122; width: 26; height: 18 }
        Part { key: "guide"; x: 243; y: 90; width: 34; height: 34; label: "" }
    }
}
