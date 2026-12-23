import QtQuick

// Chooses a Proton version: the newest of a kind, or one that's installed.
Picker {
    id: root
    property bool forGame: false // adds "Default", for a game that follows Settings
    property string value: ""
    current: value
    options: {
        const list = forGame ? [{ label: qsTr("Default (%1)").arg(Proton.nameOf(Settings.defaultProton)), value: "" }]
                             : [{ label: Proton.nameOf(""), value: "" }]
        list.push({ label: Proton.nameOf("GE-Proton"), value: "GE-Proton" })
        for (const b of Proton.installed) list.push({ label: b.name, value: b.path })
        if (value !== "" && !list.some(o => o.value === value)) list.push({ label: Proton.nameOf(value), value: value })
        return list
    }
}
