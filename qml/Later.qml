import QtQuick

// A page or dialog that's made when it's first needed, and kept from then on. Most of them aren't
// opened in a session, and making them all took longer than everything else at the start.
QtObject {
    id: root
    default property Component what
    property var into         // what it belongs to: an item, or the window for a dialog
    property var item: null
    function get() {
        if (!item) item = what.createObject(into)
        return item
    }
}
