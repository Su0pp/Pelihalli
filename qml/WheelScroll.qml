import QtQuick
import Pelihalli

// Mouse-wheel and touchpad scrolling at the speed set in Settings, the same on every Qt
// version. One wheel notch moves 72 px × Settings.scrollSpeed with a short ease; touchpads
// move by their own distance × the same factor. When this view can't scroll any further
// the event is passed on, so an outer view can take over.
//
// Put it inside the Flickable or ListView it scrolls:  WheelScroll { flickable: myView }
WheelHandler {
    id: root
    property Flickable flickable
    target: null
    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad

    readonly property real notch: 72 * Settings.scrollSpeed

    property NumberAnimation anim: NumberAnimation {
        target: root.flickable
        property: "contentY"
        duration: 160
        easing.type: Easing.OutCubic
    }

    onWheel: event => {
        const f = root.flickable
        if (!f || event.angleDelta.y === 0 && event.pixelDelta.y === 0) {
            event.accepted = false
            return
        }
        const touchpad = event.pixelDelta.y !== 0
        const dy = touchpad ? event.pixelDelta.y * Settings.scrollSpeed : event.angleDelta.y / 120 * root.notch
        const top = f.originY
        const bottom = f.originY + Math.max(0, f.contentHeight - f.height)
        const from = root.anim.running ? root.anim.to : f.contentY
        const to = Math.max(top, Math.min(bottom, from - dy))
        if (to === from) {
            event.accepted = false // at the end: let an outer view scroll
            return
        }
        root.anim.stop()
        if (touchpad) {
            f.contentY = to
        } else {
            root.anim.from = f.contentY
            root.anim.to = to
            root.anim.start()
        }
        event.accepted = true
    }
}
