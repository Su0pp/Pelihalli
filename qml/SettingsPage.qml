import QtQuick
import QtQuick.Layouts

// Preferences: Steam and the other stores, colours, the library, and controllers.
Item {
    id: page

    signal setUpPad()
    signal findInstalled()
    signal addFolders()
    signal failed(string message)
    property var picker // Main's FilePicker
    signal setUpLauncher(string source)
    signal removeLauncher(string source)
    signal listGames(string source)
    signal signIn(string store)

    property string tab: "steam"
    readonly property bool wide: width >= 860
    readonly property var hours: Array.from({ length: 24 }, (_, h) => ({ label: Theme.hourText(h), value: h }))
    readonly property var tabs: [{ key: "steam", name: qsTr("Steam"), icon: Icons.steam }, { key: "stores", name: qsTr("Other stores"), icon: Icons.deals }, { key: "downloads", name: qsTr("Downloads"), icon: Icons.downloads }, { key: "emulators", name: qsTr("Emulators"), icon: Icons.controller },
        { key: "info", name: qsTr("Info and artwork"), icon: Icons.image }, { key: "deals", name: qsTr("Deals"), icon: Icons.gift }, { key: "look", name: qsTr("Look and library"), icon: Icons.palette },
        { key: "playing", name: qsTr("Playing and saves"), icon: Icons.play }, { key: "overlay", name: qsTr("Overlay and recording"), icon: Icons.overlay }, { key: "controller", name: qsTr("Controller"), icon: Icons.tune }]
    onTabChanged: body.contentY = 0
    function reset() { body.contentY = 0 }
    readonly property bool canChime: Library.canChime()
    function toDeals() { tab = "deals"; Qt.callLater(() => Nav.first(dealsCard)) }
    function toEnd() { body.contentY = Math.max(0, body.contentHeight - body.height) } // to what can't be focused down there

    Text {
        id: heading
        x: 6
        y: Theme.edge + 6
        text: qsTr("Settings")
        color: Theme.text
        font { family: Theme.font; pixelSize: Theme.textHeadline; weight: Font.Medium }
    }
    // Beside the page, or above it when there isn't room
    Flow {
        id: list
        x: 6
        anchors { top: heading.bottom; topMargin: 16 }
        width: page.wide ? 224 : page.width - Theme.edge - 6
        spacing: page.wide ? 4 : 8
        Repeater {
            model: page.tabs
            Rectangle {
                id: choice
                required property var modelData
                readonly property bool current: page.tab === modelData.key
                property bool navigable: true
                activeFocusOnTab: true
                function choose() { page.tab = modelData.key }
                Keys.onReturnPressed: event => { if (!event.isAutoRepeat) choose() }
                Keys.onEnterPressed: choose()
                Keys.onSpacePressed: choose()
                width: page.wide ? list.width : line.width + 28
                height: page.wide ? 44 : 38
                radius: current ? Theme.radiusMedium : height / 2
                color: current ? Theme.primaryContainer : page.wide ? "transparent" : Theme.surfaceHigh
                Behavior on radius { NumberAnimation { duration: Theme.medium; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springFast } }
                Behavior on color { ColorAnimation { duration: Theme.fast } }
                FocusRing { target: choice }
                Rectangle { anchors.fill: parent; radius: parent.radius; color: Theme.text; opacity: over.pressed ? 0.12 : over.containsMouse && !choice.current ? 0.06 : 0 }
                Row {
                    id: line
                    x: 14
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 10
                    Icon { anchors.verticalCenter: parent.verticalCenter; path: choice.modelData.icon; size: 20; color: choice.current ? Theme.primaryContainerText : Theme.textMuted }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: choice.modelData.name; color: choice.current ? Theme.primaryContainerText : Theme.textDim; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                }
                MouseArea { id: over; anchors.fill: parent; hoverEnabled: Input.device === "mouse"; cursorShape: Qt.PointingHandCursor; onClicked: choice.choose() }
            }
        }
    }

    Flickable {
        id: body
        anchors { left: page.wide ? list.right : parent.left; leftMargin: page.wide ? 24 : 0; right: parent.right; bottom: parent.bottom; top: page.wide ? parent.top : list.bottom; topMargin: page.wide ? 0 : 12 }
        contentHeight: col.implicitHeight + Theme.edge + 72
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        WheelScroll { flickable: body }

    ColumnLayout {
        id: col
        x: 6
        y: page.wide ? Theme.edge + 6 : 6
        width: Math.min(body.width - Theme.edge - 6, 980)
        spacing: Theme.pad

        Card {
            visible: page.tab === "steam"
            Layout.fillWidth: true
            title: qsTr("Steam")
            subtitle: Library.steamFolder === "" ? qsTr("Not found on this computer")
                    : Library.steamUser !== "" ? qsTr("Signed in as %1").arg(Library.steamUser) : Library.steamFolder
            icon: Icons.steam
            accent: Theme.cyan
            lobes: 8; hoverLobes: 10

            SettingRow {
                title: qsTr("Installed games")
                description: qsTr("Found automatically, on every drive Steam uses.")
                Button { icon: Icons.refresh; text: Library.scanning ? qsTr("Looking…") : qsTr("Look again"); enabled: !Library.scanning; onClicked: Library.rescan() }
            }
            SettingRow {
                title: qsTr("All the games you own")
                description: Library.hasSteamKey ? qsTr("Your Web API key is saved in a file only you can read.")
                                                 : qsTr("To list games that aren't installed, Steam needs your own Web API key. It's free: create one on Steam's page and paste it here.")
                Row {
                    spacing: 8
                    Button { visible: Library.hasSteamKey; icon: Icons.refresh; text: qsTr("Refresh"); onClicked: Library.fetchOwned() }
                    Button { visible: Library.hasSteamKey; kind: "text"; text: qsTr("Remove key"); onClicked: Library.setSteamKey("") }
                    Button { visible: !Library.hasSteamKey; icon: Icons.open; text: qsTr("Get a key"); onClicked: Qt.openUrlExternally("https://steamcommunity.com/dev/apikey") }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: !Library.hasSteamKey
                spacing: 8
                TextEntry { id: key; Layout.fillWidth: true; secret: true; icon: Icons.key; placeholder: qsTr("Steam Web API key"); onAccepted: save.clicked() }
                Button {
                    id: save
                    kind: "filled"
                    text: qsTr("Save")
                    enabled: key.text.trim() !== ""
                    onClicked: { Library.setSteamKey(key.text); if (Library.hasSteamKey) { key.text = ""; Nav.first(page) } }
                }
            }
        }

        StoreCard {
            visible: page.tab === "stores"
            store: "epic"; accent: Theme.blue; lobes: 9; hoverLobes: 7; onSignIn: page.signIn(store) }
        StoreCard {
            visible: page.tab === "stores"
            store: "gog"; accent: Theme.purple; lobes: 6; hoverLobes: 9; onSignIn: page.signIn(store)
            SettingRow {
                visible: Library.stores.accounts.gog?.state === "in"
                title: qsTr("Unlock achievements while playing")
                description: qsTr("In Windows versions of games that have them. Comet stands in for GOG Galaxy beside the game and is fetched the first time.")
                Switch { checked: Settings.gogAchievements; onToggled: Settings.gogAchievements = !Settings.gogAchievements }
            }
            SettingRow {
                visible: Library.stores.accounts.gog?.state === "in" && Settings.gogAchievements
                title: qsTr("Show them as they unlock")
                description: Layer.works && Settings.achievementCards ? qsTr("As a card that comes in from the left, on top of the game") : qsTr("As a notification over the game, also when others are held back.")
                Row {
                    spacing: 8
                    Button { kind: "text"; text: qsTr("Try it"); visible: Settings.achievementPopups; onClicked: Library.sampleAchievement(false) }
                    Button { kind: "text"; text: qsTr("A rare one"); visible: Settings.achievementPopups; onClicked: Library.sampleAchievement(true) }
                    Switch { anchors.verticalCenter: parent.verticalCenter; checked: Settings.achievementPopups; onToggled: Settings.achievementPopups = !Settings.achievementPopups }
                }
            }
            SettingRow {
                id: cardRow
                visible: Layer.works && Library.stores.accounts.gog?.state === "in" && Settings.gogAchievements && Settings.achievementPopups
                title: qsTr("How they look")
                Picker {
                    row: cardRow
                    options: [{ label: qsTr("Card, top left"), value: "top" }, { label: qsTr("Card, left in the middle"), value: "middle" }, { label: qsTr("Card, bottom left"), value: "bottom" }, { label: qsTr("Notification"), value: "" }]
                    current: Settings.achievementCards ? Settings.achievementPlace : ""
                    onPicked: v => { Settings.achievementCards = v !== ""; if (v !== "") Settings.achievementPlace = v }
                }
            }
            SettingRow {
                visible: Library.stores.accounts.gog?.state === "in" && Settings.gogAchievements && Settings.achievementPopups
                title: qsTr("Sound")
                description: !page.canChime ? qsTr("Needs pw-play (PipeWire) or paplay (PulseAudio), which isn't installed.")
                    : Settings.achievementSoundFile !== "" ? Settings.achievementSoundFile : qsTr("A short chime, and a longer one for rare achievements")
                Row {
                    spacing: 8
                    Button { kind: "text"; text: qsTr("Own file…"); visible: page.canChime && Settings.achievementSound && Settings.achievementSoundFile === ""; onClicked: page.picker.pick(qsTr("A sound for achievements"), ["flac", "wav", "ogg", "oga", "mp3", "opus"], "", p => Settings.achievementSoundFile = p) }
                    Button { kind: "text"; text: qsTr("Pelihalli's own"); visible: page.canChime && Settings.achievementSound && Settings.achievementSoundFile !== ""; onClicked: Settings.achievementSoundFile = "" }
                    Switch { anchors.verticalCenter: parent.verticalCenter; enabled: page.canChime; checked: Settings.achievementSound && page.canChime; onToggled: Settings.achievementSound = !Settings.achievementSound }
                }
            }
            SettingRow {
                visible: page.canChime && Library.stores.accounts.gog?.state === "in" && Settings.gogAchievements && Settings.achievementPopups && Settings.achievementSound
                title: qsTr("Its volume")
                description: qsTr("%1 %").arg(Settings.achievementVolume)
                Slider { from: 0; to: 100; stepSize: 10; value: Settings.achievementVolume; accent: Theme.purple; onMoved: v => Settings.achievementVolume = v }
            }
        }
        StoreCard {
            visible: page.tab === "stores"
            store: "itch"; accent: Theme.red; lobes: 7; hoverLobes: 9; onSignIn: page.signIn(store)
            about: qsTr("Install, update and play them here. A free game you didn't buy shows up once it's in one of your collections on itch.io.")
            before: qsTr("You make a key for Pelihalli on itch.io and paste it here. Pelihalli never sees your password.")
        }
        StoreCard {
            visible: page.tab === "stores"
            store: "humble"; accent: Theme.orange; lobes: 8; hoverLobes: 6; onSignIn: page.signIn(store)
            about: qsTr("The DRM-free ones for Linux and Windows. Keys for Steam and other stores are redeemed there, so they aren't listed.")
            before: qsTr("Humble Bundle has no sign-in for other programs, so this uses the one in your browser. It takes a few more steps than the others.")
        }

        Card {
            visible: page.tab === "stores"
            Layout.fillWidth: true
            title: qsTr("Other launchers")
            subtitle: Library.umuFound ? qsTr("Their games run through them, with Proton") : qsTr("They need umu-launcher, which isn't installed")
            icon: Icons.controller
            accent: Theme.green
            lobes: 7; hoverLobes: 10

            Repeater {
                model: ["ea", "ubisoft", "battlenet"]
                LauncherRow {
                    required property string modelData
                    launcher: modelData
                    onSetUp: page.setUpLauncher(launcher)
                    onRemove: page.removeLauncher(launcher)
                    onListGames: page.listGames(launcher)
                }
            }
        }

        Card {
            visible: page.tab === "downloads"
            Layout.fillWidth: true
            title: qsTr("Downloads")
            subtitle: qsTr("From Epic Games, GOG, itch.io and Humble Bundle. Steam has settings of its own.")
            icon: Icons.downloads
            accent: Theme.blue
            lobes: 8; hoverLobes: 10

            SettingRow {
                title: qsTr("Speed limit")
                description: qsTr("For all of Pelihalli's downloads together, mods and Proton included.")
                Picker { options: [{ label: qsTr("None"), value: 0 }].concat(Theme.speeds); current: Settings.downloadLimit; onPicked: v => { Settings.downloadLimit = v; Library.pace.look() } }
            }
            SettingRow {
                title: qsTr("While you play")
                description: Settings.downloadPlaying < 0 ? qsTr("Games stop downloading, and go on when you close the game.") : Settings.downloadPlaying > 0 ? qsTr("Slower while a game runs.") : qsTr("Downloads go on as usual.")
                Picker {
                    options: [{ label: qsTr("Go on"), value: 0 }, { label: qsTr("Pause"), value: -1 }].concat(Theme.speeds.map(s => ({ label: qsTr("At most %1").arg(s.label), value: s.value })))
                    current: Settings.downloadPlaying
                    onPicked: v => { Settings.downloadPlaying = v; Library.pace.look() }
                }
            }
            SettingRow {
                title: qsTr("Only at set hours")
                description: qsTr("For cheaper or quieter times. Pelihalli has to be running then, which it can be in the tray.")
                Switch { checked: Settings.downloadHours; onToggled: { Settings.downloadHours = !Settings.downloadHours; Library.pace.look() } }
            }
            SettingRow {
                visible: Settings.downloadHours
                title: qsTr("From")
                Picker { options: page.hours; current: Settings.downloadFrom; onPicked: v => { Settings.downloadFrom = v; Library.pace.look() } }
            }
            SettingRow {
                visible: Settings.downloadHours
                title: qsTr("Until")
                description: Settings.downloadFrom === Settings.downloadTo ? qsTr("The same as the start, so any time is fine") : Settings.downloadTo < Settings.downloadFrom ? qsTr("The next day") : ""
                Picker { options: page.hours; current: Settings.downloadTo; onPicked: v => { Settings.downloadTo = v; Library.pace.look() } }
            }
        }

        Card {
            visible: page.tab === "stores"
            Layout.fillWidth: true
            title: "Minecraft"
            subtitle: qsTr("Instances of Louhos and Prism Launcher, each as a game")
            icon: Icons.cube
            accent: Theme.cyan
            lobes: 4; hoverLobes: 8

            SettingRow {
                readonly property var all: Library.minecraftLaunchers
                readonly property string names: all.map(l => l.name).filter((n, i, a) => a.indexOf(n) === i).join(qsTr(" and "))
                readonly property int count: all.reduce((n, l) => n + l.count, 0)
                title: qsTr("Show them in the library")
                description: all.length === 0 ? qsTr("Neither Louhos nor Prism Launcher was found. Their instances show up here once there are some.")
                           : !Library.minecraft ? qsTr("Found: %1").arg(names)
                           : count === 1 ? qsTr("1 instance, from %1, which starts it and has its mods and settings.").arg(names)
                           : qsTr("%1 instances, from %2. The launcher starts them, and is where their mods and settings are.").arg(count).arg(names)
                Switch { checked: Library.minecraft; onToggled: Library.minecraft = !Library.minecraft }
            }
        }

        EmulatorsCard { visible: page.tab === "emulators"; Layout.fillWidth: true; picker: page.picker; onAddFolders: page.addFolders(); onFailed: m => page.failed(m) }
        Card {
            visible: page.tab === "info"
            Layout.fillWidth: true
            title: qsTr("Info and artwork")
            subtitle: !Settings.online ? qsTr("Off") : [qsTr("Steam's store"), Library.online.hasGridKey ? "SteamGridDB" : "", Library.online.hasIgdbKeys ? "IGDB" : ""].filter(t => t).join(", ")
            icon: Icons.image
            accent: Theme.yellow
            lobes: 7; hoverLobes: 9

            SettingRow {
                title: qsTr("Look games up online")
                description: qsTr("Descriptions, screenshots, missing pictures and achievements. The names of games that aren't from Steam are sent to find them.")
                Switch { checked: Settings.online; onToggled: Settings.online = !Settings.online }
            }
            SettingRow {
                title: "SteamGridDB"
                description: qsTr("Covers, backgrounds and logos made by its users, to choose from. Free; needs an account.")
                Row {
                    Button { visible: !Library.online.hasGridKey; icon: Icons.open; text: qsTr("Get a key"); onClicked: Qt.openUrlExternally("https://www.steamgriddb.com/profile/preferences/api") }
                    Button { visible: Library.online.hasGridKey; kind: "text"; text: qsTr("Remove key"); onClicked: Library.online.setGridKey("") }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: !Library.online.hasGridKey
                spacing: 8
                TextEntry { id: gridKey; Layout.fillWidth: true; secret: true; icon: Icons.key; placeholder: qsTr("SteamGridDB API key"); onAccepted: saveGrid.clicked() }
                Button { id: saveGrid; kind: "filled"; text: qsTr("Save"); enabled: gridKey.text.trim() !== ""; onClicked: Library.online.setGridKey(gridKey.text) }
            }
            SettingRow {
                title: "IGDB"
                description: qsTr("Info for games Steam doesn't sell, and how long games take. Free; register an app with Twitch, with the type Confidential and http://localhost as the address.")
                Row {
                    Button { visible: !Library.online.hasIgdbKeys; icon: Icons.open; text: qsTr("Get keys"); onClicked: Qt.openUrlExternally("https://dev.twitch.tv/console/apps/create") }
                    Button { visible: Library.online.hasIgdbKeys; kind: "text"; text: qsTr("Remove keys"); onClicked: Library.online.setIgdbKeys("", "") }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: !Library.online.hasIgdbKeys
                spacing: 8
                TextEntry { id: igdbId; Layout.fillWidth: true; icon: Icons.key; placeholder: qsTr("Client ID") }
                TextEntry { id: igdbSecret; Layout.fillWidth: true; secret: true; icon: Icons.key; placeholder: qsTr("Client secret"); onAccepted: saveIgdb.clicked() }
                Button { id: saveIgdb; kind: "filled"; text: qsTr("Save"); enabled: igdbId.text.trim() !== "" && igdbSecret.text.trim() !== ""; onClicked: Library.online.setIgdbKeys(igdbId.text, igdbSecret.text) }
            }
            SettingRow {
                title: "RetroAchievements"
                description: Library.achievements.retroUser ? qsTr("Achievements of emulated games, for %1.").arg(Library.achievements.retroUser)
                    : qsTr("Achievements of emulated games. Needs an account there, and the emulator signed in to it.")
                Row {
                    Button { visible: !Library.achievements.retroUser; icon: Icons.open; text: qsTr("Get a key"); onClicked: Qt.openUrlExternally("https://retroachievements.org/settings") }
                    Button { visible: !!Library.achievements.retroUser; kind: "text"; text: qsTr("Remove key"); onClicked: Library.achievements.setRetro("", "") }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: !Library.achievements.retroUser
                spacing: 8
                TextEntry { id: retroUser; Layout.fillWidth: true; icon: Icons.controller; placeholder: qsTr("User name") }
                TextEntry { id: retroKey; Layout.fillWidth: true; secret: true; icon: Icons.key; placeholder: qsTr("Web API key"); onAccepted: saveRetro.clicked() }
                Button {
                    id: saveRetro
                    kind: "filled"
                    text: Library.achievements.retroChecking ? qsTr("Checking…") : qsTr("Save")
                    enabled: !Library.achievements.retroChecking && retroUser.text.trim() !== "" && retroKey.text.trim() !== ""
                    onClicked: if (enabled) Library.achievements.setRetro(retroUser.text, retroKey.text)
                }
            }
            SettingRow {
                title: "mod.io"
                description: Library.mods.hasModio ? qsTr("Mods from mod.io can be found and installed.")
                    : qsTr("Mods for some games. Free; mod.io shows the key and an address that goes with it under API access.")
                Row {
                    Button { visible: !Library.mods.hasModio; icon: Icons.open; text: qsTr("Get a key"); onClicked: Qt.openUrlExternally("https://mod.io/me/access") }
                    Button { visible: Library.mods.hasModio; kind: "text"; text: qsTr("Remove key"); onClicked: Library.mods.setModio("", "") }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: !Library.mods.hasModio
                spacing: 8
                TextEntry { id: modioPath; Layout.fillWidth: true; icon: Icons.link; placeholder: "https://u-12345.modapi.io/v1" }
                TextEntry { id: modioKey; Layout.fillWidth: true; secret: true; icon: Icons.key; placeholder: qsTr("API key"); onAccepted: saveModio.clicked() }
                Button {
                    id: saveModio
                    kind: "filled"
                    text: Library.mods.modioChecking ? qsTr("Checking…") : qsTr("Save")
                    enabled: !Library.mods.modioChecking && modioPath.text.trim() !== "" && modioKey.text.trim() !== ""
                    onClicked: if (enabled) Library.mods.setModio(modioPath.text, modioKey.text)
                }
            }
            Connections {
                target: Library.mods
                function onKeysChanged() { if (Library.mods.hasModio) { modioPath.text = ""; modioKey.text = "" } }
            }
            Connections {
                target: Library.achievements
                function onRetroChanged() { if (Library.achievements.retroUser) { retroUser.text = ""; retroKey.text = "" } }
            }
            Connections {
                target: Library.online
                function onKeysChanged() { gridKey.text = ""; igdbId.text = ""; igdbSecret.text = "" }
            }
        }

        Card {
            id: dealsCard
            visible: page.tab === "deals"
            Layout.fillWidth: true
            title: qsTr("Deals")
            subtitle: Library.deals.hasKey ? qsTr("Free games, and prices and bundles from GG.deals") : qsTr("Free games. Prices and bundles need a key.")
            icon: Icons.deals
            accent: Theme.green
            lobes: 9; hoverLobes: 6

            SettingRow {
                title: "GG.deals"
                description: qsTr("What the games on your wishlist cost, and bundles. Free; needs an account. You make the key in your settings there.")
                Row {
                    Button { visible: !Library.deals.hasKey; icon: Icons.open; text: qsTr("Get a key"); onClicked: Qt.openUrlExternally("https://gg.deals/api/") }
                    Button { visible: Library.deals.hasKey; kind: "text"; text: qsTr("Remove key"); onClicked: Library.deals.setKey("") }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: !Library.deals.hasKey
                spacing: 8
                TextEntry { id: ggKey; Layout.fillWidth: true; secret: true; icon: Icons.key; placeholder: qsTr("GG.deals API key"); onAccepted: saveGg.clicked() }
                Button { id: saveGg; kind: "filled"; text: Library.deals.checking ? qsTr("Checking…") : qsTr("Save"); enabled: !Library.deals.checking && ggKey.text.trim() !== ""; onClicked: if (enabled) Library.deals.setKey(ggKey.text) }
            }
            Connections {
                target: Library.deals
                function onKeyChanged() { if (Library.deals.hasKey) ggKey.text = "" }
            }
            SettingRow {
                title: qsTr("Tell me about free games")
                description: qsTr("A notification when there's a new one, while Pelihalli is open or in the tray. Not for ones you have, or keys from other sites.")
                Switch { checked: Settings.freeNotices; onToggled: Settings.freeNotices = !Settings.freeNotices }
            }
            SettingRow {
                visible: Library.deals.hasKey
                title: qsTr("Tell me about the wishlist")
                description: qsTr("When a game gets down to its lowest price so far, or to the price you've set for it")
                Switch { checked: Settings.wishNotices; onToggled: Settings.wishNotices = !Settings.wishNotices }
            }
            SettingRow {
                visible: Library.deals.hasKey
                title: qsTr("Count key shops")
                description: qsTr("They resell keys, often for less. Where those come from isn't always clear, and a store can take a game back.")
                Switch { checked: Settings.keyshops; onToggled: { Settings.keyshops = !Settings.keyshops; Library.deals.regionChanged() } }
            }
            SettingRow {
                visible: Library.deals.hasKey
                title: qsTr("Prices for")
                Picker { options: Library.deals.regions; current: Settings.dealsRegion; onPicked: v => { Settings.dealsRegion = v; Library.deals.regionChanged() } }
            }
        }

        Card {
            visible: page.tab === "look"
            Layout.fillWidth: true
            title: qsTr("Appearance")
            subtitle: ColorScheme.fromWallpaper ? qsTr("Following your wallpaper") : qsTr("Tokyo Night")
            icon: Icons.palette
            accent: Theme.orange
            lobes: 9; hoverLobes: 6

            SettingRow {
                title: qsTr("Colour scheme")
                description: qsTr("Wallpaper turns Tokyo Night towards the colours of the wallpaper NewShell or hyprpaper set on this screen.")
                Segmented {
                    options: [{ label: qsTr("Wallpaper"), value: "wallpaper" }, { label: qsTr("Tokyo Night"), value: "tokyonight" }]
                    current: Settings.colorMode
                    onPicked: v => Settings.colorMode = v
                }
            }
            SettingRow {
                title: qsTr("Cover size")
                description: qsTr("%1 pixels wide").arg(Settings.coverSize)
                Slider { from: 120; to: 320; stepSize: 20; value: Settings.coverSize; accent: Theme.orange; onMoved: v => Settings.coverSize = v }
            }
            SettingRow {
                title: qsTr("Scroll speed")
                description: qsTr("%1×").arg(Settings.scrollSpeed.toLocaleString(Qt.locale(), "f", 2))
                Slider { from: 0.5; to: 3; stepSize: 0.25; value: Settings.scrollSpeed; accent: Theme.orange; onMoved: v => Settings.scrollSpeed = v }
            }
            SettingRow {
                title: qsTr("Start in full screen")
                description: qsTr("F11 switches at any time.")
                Switch { checked: Settings.startFullscreen; onToggled: Settings.startFullscreen = !Settings.startFullscreen }
            }
            SettingRow {
                title: qsTr("Start in couch mode")
                description: qsTr("Big covers for a TV and a controller. F10, or a controller's View button, switches at any time.")
                Switch { checked: Settings.startCouch; onToggled: Settings.startCouch = !Settings.startCouch }
            }
            SettingRow {
                title: qsTr("Size in couch mode")
                description: qsTr("%1 %").arg(Math.round(Settings.couchSize * 100))
                Slider { from: 0.7; to: 1.5; stepSize: 0.1; value: Settings.couchSize; accent: Theme.orange; onMoved: v => Settings.couchSize = v }
            }
            SettingRow {
                title: qsTr("Screenshots behind the shelves")
                description: qsTr("In couch mode, after staying on a game for a moment. Yours first, then the store's.")
                Switch { checked: Settings.couchPictures; onToggled: Settings.couchPictures = !Settings.couchPictures }
            }
            SettingRow {
                title: qsTr("Screensaver in couch mode")
                description: qsTr("Pictures of your games, once nothing has been pressed for a while.")
                Picker { options: [{ label: qsTr("Never"), value: 0 }].concat([2, 5, 10, 20].map(n => ({ label: qsTr("After %1 minutes").arg(n), value: n }))); current: Settings.couchSaver; onPicked: v => Settings.couchSaver = v }
            }
            SettingRow {
                title: qsTr("Icon in the system tray")
                description: qsTr("With the games you played last. Needs a bar or panel that has a tray.")
                Switch { checked: Settings.trayIcon; onToggled: Settings.trayIcon = !Settings.trayIcon }
            }
            SettingRow {
                visible: Settings.trayIcon
                title: qsTr("Keep running when the window is closed")
                description: qsTr("Downloads go on, and the icon brings the window back. Ctrl+Q quits.")
                Switch { checked: Settings.closeToTray; onToggled: Settings.closeToTray = !Settings.closeToTray }
            }
        }

        Card {
            visible: page.tab === "look"
            Layout.fillWidth: true
            title: qsTr("Library")
            subtitle: qsTr("%1 entries, with soundtracks and tools").arg(Library.revision >= 0 ? Library.games.rowCount() : 0)
            icon: Icons.games
            accent: Theme.green
            lobes: 6; hoverLobes: 8

            SettingRow {
                title: qsTr("Show hidden games")
                description: qsTr("Dimmed, among the others. Hide a game from its menu.")
                Switch { checked: Settings.showHidden; onToggled: Settings.showHidden = !Settings.showHidden }
            }
            SettingRow {
                title: qsTr("One entry for each game")
                description: qsTr("A game you have from several stores is shown once, with its playtime added up. Choose which copy to play on its page.")
                Switch { checked: Settings.mergeCopies; onToggled: Settings.mergeCopies = !Settings.mergeCopies }
            }
            SettingRow {
                title: qsTr("Games from other launchers")
                description: qsTr("Adds what's already installed with Epic's new launcher, Heroic, Legendary, Rare, Lutris or Bottles, without downloading it again.")
                Button { icon: Icons.search; text: qsTr("Look for games"); onClicked: page.findInstalled() }
            }
            SettingRow {
                title: qsTr("Installed games in the app menu")
                description: qsTr("So your launcher finds them. They start without opening Pelihalli's window. A single game can be added from its own menu.")
                Switch { checked: Library.shortcuts.all; onToggled: Library.shortcuts.all = !Library.shortcuts.all }
            }
        }

        Card {
            visible: page.tab === "playing"
            Layout.fillWidth: true
            title: qsTr("Save backups")
            subtitle: qsTr("For games whose saves aren't kept by Epic's or GOG's cloud")
            icon: Icons.saveBackup
            accent: Theme.yellow
            lobes: 8; hoverLobes: 11

            SettingRow {
                title: qsTr("Back up saves after playing")
                description: qsTr("When they have changed. The last 8 backups of each game are kept. Where games keep their saves is looked up in the Ludusavi project's list.")
                Switch { checked: Library.backups.automatic; onToggled: Library.backups.automatic = !Library.backups.automatic }
            }
            SettingRow {
                title: qsTr("Folder")
                description: Library.backups.folder
                Row {
                    spacing: 8
                    Button { kind: "text"; icon: Icons.open; text: qsTr("Open"); onClicked: Library.backups.openFolder() }
                    Button { text: qsTr("Change…"); onClicked: page.picker.pickFolder(qsTr("Where to keep the backups"), Library.backups.folder, p => Library.backups.moveTo(p)) }
                }
            }
            SettingRow {
                readonly property var round: Library.backups.round
                title: qsTr("All installed games")
                description: round.count ? qsTr("%1 of %2").arg(round.at).arg(round.count) : qsTr("Backs up every game whose saves are found.")
                Button { icon: Icons.saveBackup; text: Library.backups.round.count ? qsTr("Backing up…") : qsTr("Back up now"); enabled: !Library.backups.round.count; onClicked: Library.backups.backUpAll() }
            }
        }

        Card {
            id: archiveCard
            property bool keys
            visible: page.tab === "playing"
            Layout.fillWidth: true
            title: qsTr("Backup of Pelihalli")
            subtitle: qsTr("Settings, playtime, collections, notes, your wishlist and artwork you've chosen, in one file. Not the games or their saves.")
            icon: Icons.archive
            accent: Theme.cyan
            lobes: 7; hoverLobes: 9

            SettingRow {
                title: qsTr("With sign-ins and keys")
                description: qsTr("So you don't have to sign in again. Whoever has the file can use them, so keep it to yourself.")
                Switch { checked: archiveCard.keys; onToggled: archiveCard.keys = !archiveCard.keys }
            }
            SettingRow {
                title: qsTr("Back up")
                description: Library.archive.last > 0 ? qsTr("Last %1, to %2").arg(Theme.moment(Library.archive.last)).arg(Library.archive.folder) : qsTr("You choose where the file goes")
                Button {
                    icon: Icons.saveBackup
                    text: Library.archive.busy ? qsTr("One moment…") : qsTr("Back up…")
                    enabled: !Library.archive.busy
                    onClicked: page.picker.pickFolder(qsTr("Where to put the backup"), Library.archive.folder, p => Library.archive.make(p, archiveCard.keys))
                }
            }
            SettingRow {
                title: qsTr("Put one back")
                description: qsTr("Pelihalli starts again with what's in the file, in place of what's here now")
                Button {
                    text: qsTr("Choose a file…")
                    enabled: !Library.archive.busy
                    onClicked: page.picker.pick(qsTr("A backup of Pelihalli"), ["gz"], Library.archive.folder + "/x", p => Library.archive.check(p), qsTr("Backups"))
                }
            }
        }

        Card {
            visible: page.tab === "overlay"
            Layout.fillWidth: true
            title: qsTr("Screenshots")
            subtitle: qsTr("Pictures and recordings made while a game was on")
            icon: Icons.camera
            accent: Theme.cyan
            lobes: 8; hoverLobes: 6

            SettingRow {
                title: qsTr("Take them with the controller")
                description: Library.captures.canTake ? qsTr("With the capture or share button, if yours has one. It rumbles when it's done. In Steam's games Steam does this.")
                                                      : qsTr("Needs grim, or Spectacle on KDE, which isn't installed.")
                Switch { enabled: Library.captures.canTake; checked: Settings.padCapture && Library.captures.canTake; onToggled: Settings.padCapture = !Settings.padCapture }
            }
            SettingRow {
                title: qsTr("Folders")
                description: qsTr("What was made in them while you played is sorted by game. Steam's screenshots are found by themselves.")
                Button { icon: Icons.plus; text: qsTr("Add…"); onClicked: page.picker.pickFolder(qsTr("A folder with screenshots or recordings"), "", p => Library.captures.addFolder(p)) }
            }
            Repeater {
                model: Library.captures.folders
                SettingRow {
                    required property string modelData
                    title: modelData
                    IconButton { icon: Icons.close; tip: qsTr("Don't look here"); onClicked: Library.captures.removeFolder(modelData) }
                }
            }
        }

        Card {
            visible: page.tab === "playing"
            Layout.fillWidth: true
            title: qsTr("Playing")
            subtitle: Library.steamLines.all ? qsTr("For all games but the launchers'. A game's launch options can differ.") : qsTr("For all games but Steam's and the launchers'. A game's launch options can differ.")
            icon: Icons.play
            accent: Theme.purple
            lobes: 9; hoverLobes: 7

            ExtrasRows { Layout.fillWidth: true }
            SettingRow {
                title: qsTr("Session reports")
                description: qsTr("How busy and warm the computer was while you played, on the game's page. With the frame rate too when “Frame rate” is on, under Overlay and recording.")
                Switch { checked: Library.reports.on; onToggled: Library.reports.on = !Library.reports.on }
            }
            SettingRow {
                visible: Library.steamLines.works
                title: qsTr("In Steam's games too")
                description: Library.steamLines.waiting === 0 ? qsTr("Sets the switches as launch options in Steam, for every installed game. What you wrote there yourself stays.")
                           : Library.steamLines.waiting === 1 ? qsTr("1 game's launch options are set once Steam is closed")
                           : qsTr("The launch options of %1 games are set once Steam is closed").arg(Library.steamLines.waiting)
                Row {
                    spacing: 12
                    Button { visible: Library.steamLines.waiting > 0 && Library.steamLines.open; anchors.verticalCenter: parent.verticalCenter; icon: Icons.restart; text: Library.steamLines.restarting ? qsTr("Restarting Steam…") : qsTr("Restart Steam now"); enabled: !Library.steamLines.restarting; onClicked: Library.steamLines.restartSteam() }
                    Switch { anchors.verticalCenter: parent.verticalCenter; checked: Library.steamLines.all; onToggled: Library.steamLines.all = !Library.steamLines.all }
                }
            }
            SettingRow {
                visible: Library.shellFound
                title: qsTr("NewShell's game mode")
                description: qsTr("Turns on when a game starts, also for games in a window, and off when it closes. Needs NewShell 0.51 or newer.")
                Switch { checked: Library.tellShell; onToggled: Library.tellShell = !Library.tellShell }
            }
        }

        Card {
            visible: page.tab === "overlay"
            Layout.fillWidth: true
            title: qsTr("Recording")
            subtitle: Library.recorder.works ? qsTr("With GPU Screen Recorder, from the overlay or with the command pelihalli --record") : qsTr("Needs GPU Screen Recorder, which isn't installed. The one from Flathub works too.")
            icon: Icons.record
            accent: Theme.red
            lobes: 6; hoverLobes: 8

            SettingRow {
                id: fpsRow
                visible: Library.recorder.works
                title: qsTr("Frames a second")
                Picker { row: fpsRow; options: [30, 60, 120, 144, 165].map(n => ({ label: String(n), value: n })); current: Settings.recordFps; onPicked: v => Settings.recordFps = v }
            }
            SettingRow {
                id: qualityRow
                visible: Library.recorder.works
                title: qsTr("Quality")
                description: qsTr("Better ones make larger files")
                Picker { row: qualityRow; options: [{ label: qsTr("Medium"), value: "medium" }, { label: qsTr("High"), value: "high" }, { label: qsTr("Very high"), value: "very_high" }, { label: qsTr("Ultra"), value: "ultra" }]; current: Settings.recordQuality; onPicked: v => Settings.recordQuality = v }
            }
            SettingRow {
                id: replayRow
                visible: Library.recorder.works
                title: qsTr("Instant replay")
                description: qsTr("Keeps the last while of a game in memory, for saving it after something happened: from the overlay, with pelihalli --replay, or by holding the controller's capture button. It records all the time for that, which costs some of the graphics card's power.")
                Switch { checked: Settings.replay; onToggled: Settings.replay = !Settings.replay }
            }
            SettingRow {
                id: lengthRow
                visible: Library.recorder.works && Settings.replay
                title: qsTr("Its length")
                description: Settings.replayLength > 120 ? qsTr("Long ones take a lot of memory, and more at a better quality") : ""
                Picker { row: lengthRow; options: [15, 30, 60, 120, 300, 600].map(n => ({ label: n < 60 ? qsTr("%1 seconds").arg(n) : n === 60 ? qsTr("1 minute") : qsTr("%1 minutes").arg(n / 60), value: n })); current: Settings.replayLength; onPicked: v => Settings.replayLength = v }
            }
            Text { visible: Library.recorder.works; Layout.topMargin: 6; text: qsTr("What's heard in both"); color: Theme.textDim; font { family: Theme.font; pixelSize: Theme.textSmall; weight: Font.Medium } }
            SoundRows { visible: Library.recorder.works; Layout.fillWidth: true }
        }

        Card {
            visible: page.tab === "overlay"
            Layout.fillWidth: true
            title: qsTr("Overlay")
            subtitle: Layer.works ? qsTr("The time, music, volume, achievements and more, on top of the game that's on") : qsTr("Needs a Wayland desktop such as Hyprland, niri, Sway or KDE, and layer-shell-qt when Pelihalli is built")
            icon: Icons.overlay
            accent: Theme.blue
            lobes: 8; hoverLobes: 10

            SettingRow {
                visible: Layer.works
                title: qsTr("Overlay over games")
                description: qsTr("Also over Steam's games, next to Steam's own")
                Switch { checked: Settings.overlay; onToggled: Settings.overlay = !Settings.overlay }
            }
            SettingRow {
                id: keyRow
                visible: Layer.works && Settings.overlay
                title: qsTr("Key")
                description: !Library.hotkey.works ? qsTr("Your desktop's settings have to start this with a key of your choice: %1").arg(Library.hotkey.command)
                    : Library.hotkey.taken ? qsTr("Hyprland uses this one for something else already. Choose another.")
                    : qsTr("Pelihalli sets it in Hyprland while a game has the focus. Elsewhere it does what it always does.")
                Row {
                    Picker {
                        visible: Library.hotkey.works
                        row: keyRow
                        options: [["CTRL + SHIFT + Tab", "Ctrl + Shift + Tab"], ["CTRL + Tab", "Ctrl + Tab"], ["ALT + SHIFT + Tab", "Alt + Shift + Tab"], ["CTRL + SHIFT + O", "Ctrl + Shift + O"], ["SUPER + O", "Super + O"], ["F10", "F10"], ["", qsTr("None")]].map(k => ({ label: k[1], value: k[0] }))
                        current: Settings.overlayKeys
                        onPicked: v => Settings.overlayKeys = v
                    }
                    Button { visible: !Library.hotkey.works; icon: Icons.copy; text: qsTr("Copy"); onClicked: Library.copyText(Library.hotkey.command) }
                }
            }
            SettingRow {
                id: padRow
                visible: Layer.works && Settings.overlay
                title: qsTr("On the controller")
                description: Settings.overlayPad === "both" ? qsTr("Emulators often close with these two") : Settings.overlayPad === "hold" ? qsTr("The one with two windows, or Share or Create. The game may notice that it's pressed.") : ""
                Picker {
                    row: padRow
                    options: [{ label: qsTr("Hold the View button"), value: "hold" }, { label: qsTr("View and Menu together"), value: "both" }, { label: qsTr("Nothing"), value: "" }]
                    current: Settings.overlayPad
                    onPicked: v => Settings.overlayPad = v
                }
            }
            SettingRow {
                visible: Layer.works && Settings.overlay
                title: qsTr("Frame rate")
                description: Library.performance.canMeasure ? qsTr("Shown in the overlay. Runs MangoHud along with games, as only that knows. For the ones that Pelihalli starts itself, from their next start on. Doesn't work inside Gamescope.") : qsTr("Needs MangoHud, which isn't installed")
                Switch { enabled: Library.performance.canMeasure; checked: Settings.overlayFps; onToggled: Settings.overlayFps = !Settings.overlayFps }
            }
            SettingRow {
                visible: Layer.works && Settings.overlay && Settings.overlayFps && Library.performance.canMeasure
                title: qsTr("Frame rate while playing")
                description: qsTr("Keeps the number in the corner of the game, without opening the overlay. From a game's next start on; Steam's games need their launch options set again.")
                Switch { checked: Settings.overlayFpsShown; onToggled: Settings.overlayFpsShown = !Settings.overlayFpsShown }
            }
            SettingRow {
                visible: Layer.works && Settings.overlay && Settings.overlayFps && Library.performance.canMeasure && !Library.steamLines.all
                title: qsTr("Frame rate in Steam's games")
                description: Library.steamLines.works ? qsTr("Steam starts those itself, so this has to go in a game's launch options there. “In Steam's games too”, under Playing, does that for all of them.") : qsTr("Steam starts those itself, so this has to go in a game's launch options there")
                Button { icon: Icons.copy; text: qsTr("Copy"); onClicked: Library.copyText(Library.performance.forSteam) }
            }
        }

        Card {
            visible: page.tab === "controller"
            Layout.fillWidth: true
            title: qsTr("Controller")
            subtitle: Input.padName !== "" ? Input.padName : Input.unknownPads.length ? qsTr("%1 needs setting up").arg(Input.unknownPads[0]) : qsTr("None connected")
            icon: Icons.controller
            accent: Theme.red
            lobes: 7; hoverLobes: 9

            SettingRow {
                title: qsTr("Set up the buttons")
                description: qsTr("Press each button when it's asked for, to correct or change what it does. It also counts in your own games when they use SDL or run with Proton.")
                Button { icon: Icons.tune; text: qsTr("Set up"); onClicked: page.setUpPad() }
            }
            Repeater {
                model: Input.customPads
                SettingRow {
                    required property var modelData
                    title: modelData.name
                    description: qsTr("Set up by you")
                    Button { kind: "text"; icon: Icons.trash; text: qsTr("Undo"); onClicked: Input.forgetPad(modelData.guid) }
                }
            }

            Flow {
                Layout.fillWidth: true
                spacing: 18
                Repeater {
                    model: [["confirm", qsTr("Choose")], ["back", qsTr("Back")], ["x", qsTr("Favourite")], ["y", qsTr("Search")],
                            ["menu", qsTr("Game menu")], ["shoulders", qsTr("Previous or next page")], ["triggers", qsTr("Scroll faster")]]
                    PadHint { required property var modelData; button: modelData[0]; text: modelData[1] }
                }
            }
        }

        Text {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("Pelihalli %1  ·  Qt %2").arg(Settings.version).arg(Settings.qtVersion)
            color: Theme.textFaint
            font { family: Theme.font; pixelSize: Theme.textSmall }
        }
    }
    }
}
