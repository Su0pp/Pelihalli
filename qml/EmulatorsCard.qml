import QtQuick
import QtQuick.Layouts

// Emulators in Settings: which there are, how they're started, and the folders of games.
Card {
    id: root
    property var picker // Main's FilePicker
    readonly property var emulators: Library.emulators
    readonly property var found: emulators.list.filter(e => e.found)
    readonly property var missing: emulators.list.filter(e => !e.found)
    signal addFolders()
    signal failed(string message)

    title: qsTr("Emulators")
    subtitle: found.length ? found.map(e => e.name).join(", ") : qsTr("None found")
    icon: Icons.handheld
    accent: Theme.cyan
    lobes: 8; hoverLobes: 6

    function chooseFile(e) { picker.pick(qsTr("The program to start %1 with").arg(e.name), [], "", p => emulators.setWay(e.id, p)) }

    Repeater {
        model: root.found
        SettingRow {
            id: row
            required property var modelData
            title: modelData.name
            description: modelData.consoles + (modelData.needs ? "\n" + modelData.needs : "")
            Row {
                spacing: 8
                Button { kind: "text"; icon: Icons.open; text: qsTr("Open"); onClicked: { const e = root.emulators.open(row.modelData.id); if (e) root.failed(e) } }
                Picker {
                    options: row.modelData.ways.map(w => ({ label: w.name, value: w.id })).concat([{ label: qsTr("Another file…"), value: "file" }])
                    current: row.modelData.way
                    onPicked: v => v === "file" ? root.chooseFile(row.modelData) : root.emulators.setWay(row.modelData.id, v)
                }
            }
        }
    }
    SettingRow {
        visible: root.missing.length > 0
        title: qsTr("Not found")
        description: qsTr("%1. Regular programs, Flatpaks, and AppImages in Applications or Downloads are found by themselves. Anything else can be chosen here.").arg(root.missing.map(e => e.name).join(", "))
        Picker {
            options: [{ label: qsTr("Choose a file"), value: "" }].concat(root.missing.map(e => ({ label: e.name, value: e.id })))
            current: ""
            onPicked: v => { const e = root.missing.find(m => m.id === v); if (e) root.chooseFile(e) }
        }
    }
    SettingRow {
        visible: root.found.some(e => e.id === "retroarch")
        title: qsTr("Save states in the overlay")
        description: qsTr("For games in RetroArch: save, go back and fast-forward from the overlay. New states don't replace older ones. RetroArch's own settings are put back when it closes.")
        Switch { checked: Library.states.on; onToggled: Library.states.on = !Library.states.on }
    }
    SettingRow {
        visible: root.found.some(e => e.id === "retroarch") && Library.states.on
        title: qsTr("Rewinding")
        description: qsTr("For consoles up to the Super Nintendo and Mega Drive, and the handhelds of their time. Uses a little more of the processor. For others it can be turned on in RetroArch itself.")
        Switch { checked: Library.states.rewinds; onToggled: Library.states.rewinds = !Library.states.rewinds }
    }
    Rectangle { Layout.fillWidth: true; height: 1; color: Theme.outline }
    Repeater {
        model: root.emulators.folders
        SettingRow {
            id: folder
            required property var modelData
            title: modelData.name
            description: modelData.path + (!modelData.there ? qsTr("\nThis folder isn't there right now.") : "")
            Button { kind: "text"; text: qsTr("Remove"); onClicked: root.emulators.remove(folder.modelData.path) }
        }
    }
    // Consoles there's something to choose or to fix for
    Repeater {
        model: root.emulators.list ? Library.consoles(Library.revision).filter(c => root.emulators.choices(c.id).length !== 1) : []
        SettingRow {
            id: runs
            required property var modelData
            readonly property var choices: root.emulators.choices(modelData.id)
            title: qsTr("%1 runs with").arg(modelData.name)
            description: choices.length ? "" : root.emulators.missing(modelData.id)
            Picker {
                visible: runs.choices.length > 1
                options: runs.choices.map(c => ({ label: c.name, value: c.id }))
                current: root.emulators.choice(runs.modelData.id)
                onPicked: v => root.emulators.choose(runs.modelData.id, v)
            }
        }
    }
    SettingRow {
        title: qsTr("Folders of games")
        description: root.emulators.folders.length ? qsTr("New games in them show up by themselves. Removing a folder only takes its games out of the library.") : qsTr("Games in them are listed in the library and start in their emulator. The games, and the system files some consoles need, are your own to bring.")
        Row {
            spacing: 8
            Button { visible: root.emulators.folders.length > 0; kind: "text"; icon: Icons.refresh; text: root.emulators.scanning ? qsTr("Looking…") : qsTr("Look again"); enabled: !root.emulators.scanning; onClicked: root.emulators.scan() }
            Button { icon: Icons.folderPlus; text: qsTr("Add folder"); onClicked: root.addFolders() }
        }
    }
}
