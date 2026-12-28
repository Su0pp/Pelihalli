import QtQuick

// The note of one game, which saves itself.
NotePad {
    id: pad
    property string gameId
    placeholder: qsTr("What you were about to do, codes, builds, anything…")
    // From the file, or from what was written elsewhere
    function load() { const now = Library.notes.of(gameId); if (!editing && text !== now) text = now }
    onGameIdChanged: load()
    Component.onCompleted: load()
    onEdited: Library.notes.set(gameId, text)
    onVisibleChanged: if (visible) load()
    Connections { target: Library.notes; function onChanged() { pad.load() } }
}
