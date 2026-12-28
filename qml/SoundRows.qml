import QtQuick
import QtQuick.Layouts

// Which sounds go into recordings and replays. In Settings and in the overlay.
ColumnLayout {
    id: root
    spacing: 14
    function flip(key) { const all = Settings.recordSounds; Settings.recordSounds = all.includes(key) ? all.filter(k => k !== key) : all.concat([key]) }
    Repeater {
        model: [{ key: "game", name: qsTr("The game"), text: "" }, { key: "music", name: qsTr("Music"), text: qsTr("From the player that the overlay shows, which can be a browser") },
                { key: "others", name: qsTr("Everything else"), text: qsTr("Voice chat, notifications and other programs") }, { key: "microphone", name: qsTr("Microphone"), text: "" }]
        SettingRow {
            required property var modelData
            title: modelData.name
            description: modelData.text
            Switch { checked: Settings.recordSounds.includes(modelData.key); onToggled: root.flip(modelData.key) }
        }
    }
    SettingRow {
        title: qsTr("Separate tracks")
        description: qsTr("After a track with all of it, each sound gets one of its own, for changing how loud it is in a video editor")
        Switch { checked: Settings.recordTracks; onToggled: Settings.recordTracks = !Settings.recordTracks }
    }
}
