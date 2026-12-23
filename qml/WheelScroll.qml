import QtQuick

// Mouse-wheel and touchpad scrolling at the speed set in Settings, for a Flickable or one of
// the views. It lies over the view (not its scrolling content) and lets clicks and hover
// through. One wheel notch moves 72 px × Settings.scrollSpeed with a short ease; a touchpad
// follows the fingers, times the same factor. Where the view can't scroll any further the
// event is passed on.
//
// Put it inside the view it scrolls:  WheelScroll { flickable: myView }
MouseArea {
    id: root
    property Flickable flickable

    parent: flickable
    anchors.fill: parent
    z: 1000
    acceptedButtons: Qt.NoButton

    property real to: 0

    onWheel: event => {
        const f = flickable
        if (!f || event.modifiers & Qt.ControlModifier) { event.accepted = false; return }
        // On Wayland a mouse wheel reports a few pixels with every notch, like a touchpad
        // does. Only a touchpad's scrolling has a beginning and an end, though.
        const touchpad = event.phase !== Qt.NoScrollPhase && event.pixelDelta.y !== 0
        const dy = touchpad ? event.pixelDelta.y * Settings.scrollSpeed
                 : event.angleDelta.y !== 0 ? event.angleDelta.y / 120 * 72 * Settings.scrollSpeed
                 : event.pixelDelta.y * Settings.scrollSpeed
        const top = f.originY - f.topMargin
        const bottom = Math.max(top, f.originY + f.contentHeight + f.bottomMargin - f.height)
        const from = anim.running ? to : f.contentY
        const next = Math.max(top, Math.min(bottom, from - dy))
        if (dy === 0 || next === from) { event.accepted = false; return }
        to = next
        anim.stop()
        if (touchpad) {
            f.contentY = next
        } else {
            anim.from = f.contentY
            anim.to = next
            anim.start()
        }
        event.accepted = true
    }

    NumberAnimation {
        id: anim
        target: root.flickable
        property: "contentY"
        duration: 160
        easing.type: Easing.OutCubic
    }
}
