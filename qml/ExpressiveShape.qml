import QtQuick
import QtQuick.Shapes

// M3 Expressive rounded "cookie" shapes: a circle with `lobes` soft bumps.
// `morph` blends from shape A (lobesA, depthA) to shape B, so it can animate
// smoothly between, say, a 4-lobe clover and an 8-lobe cookie.
Item {
    id: root
    property color color: Theme.primaryContainer
    property int lobesA: 9
    property real depthA: 0.08
    property int lobesB: lobesA
    property real depthB: depthA
    property real morph: 0
    property real spin: 0 // degrees

    implicitWidth: 96
    implicitHeight: 96

    function points() {
        const n = 120
        const cx = width / 2, cy = height / 2
        const R = Math.min(width, height) / 2
        const pts = []
        const s = spin * Math.PI / 180
        for (let i = 0; i <= n; ++i) {
            const t = i / n * Math.PI * 2
            const ra = 1 - depthA + depthA * Math.cos(lobesA * t)
            const rb = 1 - depthB + depthB * Math.cos(lobesB * t)
            const r = R * (ra * (1 - morph) + rb * morph)
            pts.push(Qt.point(cx + r * Math.cos(t + s), cy + r * Math.sin(t + s)))
        }
        return pts
    }

    Shape {
        anchors.fill: parent
        layer.enabled: true
        layer.samples: 4
        layer.smooth: true

        ShapePath {
            fillColor: root.color
            strokeColor: "transparent"
            strokeWidth: 0
            PathPolyline { path: root.points() }
        }
    }
}
