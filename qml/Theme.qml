pragma Singleton
import QtQuick

// Tokyo Night colours with Material 3 Expressive shapes and motion (same values as Kuva, Kansio and Mittari).
// Colour names avoid the `on` + capital prefix, which QML reads as a signal handler.
QtObject {
    // Colours from ColorScheme (C++): Tokyo Night, or turned towards the wallpaper.
    // Main binds this; any name missing falls back to the Tokyo Night value here.
    property var pal: ({})

    // How much bigger everything is in couch mode; Main binds it, and popups follow
    property real zoom: 1
    property real couchZoom: 1 // the same in couch mode, and still that while it's kept behind the window

    // Surfaces, darkest to lightest
    readonly property color bgDark: pal.bgDark ?? "#16161e"
    readonly property color bg: pal.bg ?? "#1a1b26"
    readonly property color surface: pal.surface ?? "#1f2335"
    readonly property color surfaceHigh: pal.surfaceHigh ?? "#24283b"
    readonly property color surfaceHighest: pal.surfaceHighest ?? "#292e42"
    readonly property color outline: pal.outline ?? "#3b4261"
    readonly property color outlineDim: pal.outlineDim ?? "#2a2f45"

    // Text
    readonly property color text: pal.text ?? "#c0caf5"
    readonly property color textDim: pal.textDim ?? "#a9b1d6"
    readonly property color textMuted: pal.textMuted ?? "#737aa2"
    readonly property color textFaint: pal.textFaint ?? "#565f89"

    // Accents
    readonly property color blue: pal.blue ?? "#7aa2f7"
    readonly property color cyan: pal.cyan ?? "#7dcfff"
    readonly property color purple: pal.purple ?? "#bb9af7"
    readonly property color magenta: pal.magenta ?? "#ff007c"
    readonly property color green: pal.green ?? "#9ece6a"
    readonly property color yellow: pal.yellow ?? "#e0af68"
    readonly property color orange: pal.orange ?? "#ff9e64"
    readonly property color red: pal.red ?? "#f7768e"

    readonly property color primary: blue
    readonly property color primaryText: pal.primaryText ?? "#16161e"
    readonly property color primaryContainer: pal.primaryContainer ?? "#2f3f6b"
    readonly property color primaryContainerText: pal.primaryContainerText ?? "#c8d8ff"
    readonly property color secondaryContainer: pal.secondaryContainer ?? "#3a3360"
    readonly property color secondaryContainerText: pal.secondaryContainerText ?? "#e3d4ff"

    // Type
    readonly property string font: "Google Sans"
    readonly property int textSmall: 12
    readonly property int textBody: 14
    readonly property int textTitle: 16
    readonly property int textHeadline: 24
    readonly property int textDisplay: 36

    // Shape (M3 Expressive corner scale)
    readonly property int radiusSmall: 8
    readonly property int radiusMedium: 12
    readonly property int radiusLarge: 16
    readonly property int radiusXL: 28
    readonly property int radiusXXL: 48

    // Spacing
    readonly property int gap: 8
    readonly property int pad: 16
    readonly property int edge: 20

    // Motion: expressive springs approximated with overshooting curves
    readonly property int fast: 150
    readonly property int medium: 300
    readonly property int slow: 500
    readonly property var springFast: [0.42, 1.67, 0.21, 0.9, 1, 1]      // spatial, small items
    readonly property var springDefault: [0.38, 1.21, 0.22, 1.0, 1, 1]   // spatial, panels
    readonly property var emphasized: [0.2, 0.0, 0.0, 1.0, 1, 1]         // effects (opacity, colour)

    // A steady accent for a name, for fallback icons.
    function nameColor(s) {
        const cs = [blue, cyan, purple, green, yellow, orange, red]
        let h = 0
        for (let i = 0; i < s.length; ++i) h = (h * 31 + s.charCodeAt(i)) >>> 0
        return cs[h % cs.length]
    }

    function tint(c, a) { return Qt.rgba(c.r, c.g, c.b, a) }

    // "12 % of players have it"
    function rarity(percent) {
        return percent < 0 ? "" : qsTr("%1 % of players have it").arg(percent > 0 && percent < 0.1 ? "<" + (0.1).toLocaleString(Qt.locale(), "f", 1) : percent.toLocaleString(Qt.locale(), "f", percent < 10 ? 1 : 0))
    }
    // An achievement's picture: from the internet, or a path here
    function picture(path) { return !path || path.includes("://") ? path ?? "" : file(path) }

    // The backlog: where you are with a game
    readonly property var statuses: ["next", "playing", "finished", "dropped"]
    function statusName(s) { return ({ next: qsTr("Want to play"), playing: qsTr("Playing"), finished: qsTr("Finished"), dropped: qsTr("Dropped") })[s] ?? "" }
    function statusIcon(s) { return ({ next: Icons.later, playing: Icons.playing, finished: Icons.finished, dropped: Icons.dropped })[s] ?? Icons.later }
    function statusColor(s) { return ({ next: yellow, playing: blue, finished: green, dropped: textMuted })[s] ?? textMuted }

    // ProtonDB's medals, and what's known about an anti-cheat
    function tierName(t) { return ({ native: qsTr("Native"), platinum: qsTr("Platinum"), gold: qsTr("Gold"), silver: qsTr("Silver"), bronze: qsTr("Bronze"), borked: qsTr("Borked"), pending: qsTr("Too few reports") })[t] ?? "" }
    function rating(compat) { return tierName(compat.tier) + (compat.reports ? "  ·  " + (compat.reports === 1 ? qsTr("1 report") : qsTr("%1 reports").arg(compat.reports)) : "") }
    function tierColor(t) { return ({ native: green, platinum: cyan, gold: yellow, silver: textDim, bronze: orange, borked: red })[t] ?? textMuted }
    function antiCheatName(s) { return ({ supported: qsTr("Works"), running: qsTr("Works, unofficially"), planned: qsTr("Support planned"), broken: qsTr("Doesn't work"), denied: qsTr("Blocked by its makers") })[s] ?? "" }
    function antiCheatColor(s) { return ({ supported: green, running: green, planned: yellow, broken: red, denied: red })[s] ?? textMuted }

    // Where a game comes from
    function sourceName(s) { return ({ steam: "Steam", epic: "Epic Games", gog: "GOG", itch: "itch.io", humble: "Humble Bundle", ea: "EA app", ubisoft: "Ubisoft Connect", battlenet: "Battle.net", minecraft: "Minecraft", rom: qsTr("Emulators") })[s] ?? (s && s.startsWith("rom:") ? Library.emulators.consoleName(s.slice(4)) : qsTr("My own")) }
    function sourceIcon(s) { return ({ steam: Icons.steam, epic: Icons.epic, gog: Icons.gog, itch: Icons.itch, humble: Icons.humble, ea: Icons.ea, ubisoft: Icons.ubisoft, battlenet: Icons.battlenet, minecraft: Icons.cube, rom: Icons.handheld })[s] ?? Icons.controller }
    // Stores whose games Pelihalli installs by itself; the last two only give out files
    function isStore(s) { return s === "epic" || s === "gog" || isDirect(s) }
    function isDirect(s) { return s === "itch" || s === "humble" }
    // The EA app and the like: their games run through them
    function isLauncher(s) { return s === "ea" || s === "ubisoft" || s === "battlenet" }
    // A picture from the disk as it is; art() crops to fill
    function file(path) { return path ? "file://" + encodeURI(path).replace(/#/g, "%23").replace(/\?/g, "%3F") : "" }
    // "today 14:05", "3 Dec 14:05"
    function moment(secs) {
        if (!secs) return qsTr("unknown")
        const d = new Date(secs * 1000), time = d.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
        return d.toDateString() === new Date().toDateString() ? qsTr("today %1").arg(time) : Qt.locale().toString(d, "d MMM") + (d.getFullYear() === new Date().getFullYear() ? "" : " " + d.getFullYear()) + " " + time
    }
    // How a game's cloud saves are doing, from Library.saves.state
    function savesText(s) {
        return s.busy ? qsTr("Syncing…") : !s.on ? qsTr("Off") : s.state === "synced" ? qsTr("Synced %1").arg(moment(s.when))
             : s.state === "failed" ? qsTr("Not synced") : s.state === "ask" ? qsTr("Waiting for your choice") : qsTr("Not synced yet")
    }
    function savesIcon(s) {
        return s.busy ? Icons.cloudSync : !s.on ? Icons.cloudOff : s.state === "synced" ? Icons.cloudCheck : s.state === "failed" || s.state === "ask" ? Icons.cloudAlert : Icons.cloud
    }
    // What a store is doing with a game, from Library.stores.jobs
    function timeLeft(secs) {
        return secs < 0 ? "" : secs < 60 ? qsTr("less than a minute left") : secs < 5400 ? qsTr("%1 min left").arg(Math.round(secs / 60))
             : qsTr("%1 h left").arg((secs / 3600).toLocaleString(Qt.locale(), "f", 1))
    }
    function jobText(job, long) {
        const percent = Math.floor(job.progress * 100)
        if (job.step === "waiting") return qsTr("Waiting for its turn")
        if (job.step === "paused") return job.progress > 0 ? qsTr("Paused, %1 %").arg(percent) : qsTr("Paused")
        if (job.step === "pausing") return qsTr("Pausing…")
        if (job.step === "stopping") return qsTr("Stopping…")
        if (job.action === "uninstall") return qsTr("Uninstalling…")
        if (job.action === "import") return qsTr("Looking at its files…")
        if (job.step === "preparing") return qsTr("Preparing…")
        if (job.step === "finishing") return qsTr("Fetching what it needs…")
        if (job.step === "checking") return qsTr("Checking files, %1 %").arg(percent)
        if (!long) return qsTr("Downloading, %1 %").arg(percent)
        return [qsTr("Downloading, %1 %").arg(percent), job.speed > 0 ? qsTr("%1/s").arg(Qt.locale().formattedDataSize(job.speed, 1)) : "", timeLeft(job.left)].filter(t => t).join("  ·  ")
    }

    // Limits for downloads: KiB a second, for a Picker
    readonly property var speeds: [512, 1024, 2048, 5120, 10240, 20480, 51200, 102400].map(k => ({ label: speedText(k), value: k }))
    function speedText(kib) { return qsTr("%1/s (%2 Mbit/s)").arg(Qt.locale().formattedDataSize(kib * 1024, kib % 1024 ? 1 : 0)).arg(Math.round(kib * 1024 * 8 / 1e6)) }
    function hourText(h) { return new Date(2000, 0, 1, h, 0).toLocaleTimeString(Qt.locale(), Locale.ShortFormat) }

    // "Not played", "35 min", "12.4 h", "1 204 h"
    function duration(secs) {
        if (secs <= 0) return qsTr("Not played")
        if (secs < 60) return qsTr("Under a minute")
        if (secs < 3600) return qsTr("%1 min").arg(Math.floor(secs / 60))
        const h = secs / 3600
        return qsTr("%1 h").arg(h < 100 ? h.toLocaleString(Qt.locale(), "f", 1) : Math.round(h).toLocaleString(Qt.locale(), "f", 0))
    }
    // "Today", "Yesterday", "5 days ago", then the date
    function when(secs) {
        if (secs <= 0) return qsTr("Never")
        const then = new Date(secs * 1000), now = new Date()
        const day = d => Math.floor((d.getTime() - d.getTimezoneOffset() * 60000) / 86400000)
        const days = day(now) - day(then)
        if (days <= 0) return qsTr("Today")
        if (days === 1) return qsTr("Yesterday")
        if (days < 14) return qsTr("%1 days ago").arg(days)
        return then.toLocaleDateString(Qt.locale(), Locale.ShortFormat)
    }
    // What's printed on a face button. SDL names them by position: "a" is always the lowest.
    function padGlyph(key) {
        const marks = { playstation: { a: "✕", b: "○", x: "□", y: "△" }, nintendo: { a: "B", b: "A", x: "Y", y: "X" } }
        return (marks[Input.padStyle] ?? {})[key] ?? key.toUpperCase()
    }
    // A picture from disk with rounded corners, drawn by ArtProvider
    function art(path, radius) { return path ? "image://art/" + Math.round(radius) + "/" + encodeURIComponent(path) : "" }
}
