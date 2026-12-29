import QtQuick

// Games that are free to keep right now, what the ones on the wishlist cost, and bundles.
FocusScope {
    id: page
    property string tab: "free" // "wishes" or "bundles"
    property string order: "deal"
    readonly property var deals: Library.deals
    readonly property int tick: deals.revision + Library.revision
    readonly property var allFree: { Settings.freeDlc; return deals.free(tick) }
    property string store: "" // the name of the one whose free games are shown
    onStoreChanged: { grid.currentIndex = 0; grid.positionViewAtBeginning() }
    readonly property var free: store === "" ? allFree : allFree.filter(o => o.storeName === store)
    // The big ones are always there to choose: that there's nothing is an answer too
    readonly property var stores: {
        const n = {}
        for (const o of allFree) n[o.storeName] = (n[o.storeName] ?? 0) + 1
        const usual = ["Steam", "Epic Games", "GOG", "itch.io"], rest = Object.keys(n).filter(s => !usual.includes(s))
        if (store !== "" && !usual.includes(store) && !rest.includes(store)) rest.push(store)
        return [{ label: qsTr("All stores"), value: "" }].concat(usual.concat(rest.sort()).map(s => ({ label: s + "  ·  " + (n[s] ?? 0), value: s })))
    }
    readonly property var wishes: { Settings.keyshops; return deals.wishes(order, tick) }
    readonly property var bundles: deals.bundles(tick)
    readonly property Item view: tab === "free" ? grid : tab === "wishes" ? list : packs
    signal freeMenu(var offer, Item item)
    signal wishMenu(var wish, Item item)
    signal openBundle(var bundle)
    signal addMenu(Item item)
    signal settings()

    // The list came or went while a button that's only there without one had the focus, or the list
    // itself. A menu gives the focus back a moment later, so it's looked at then too.
    readonly property int shown: view.count
    onShownChanged: Qt.callLater(settle)
    function either(names) { return names.length < 2 ? names.join("") : qsTr("%1 or %2").arg(names.slice(0, -1).join(", ")).arg(names[names.length - 1]) }
    function settle() {
        if (visible && (view.count ? first.activeFocus || setUp.activeFocus : view.activeFocus)) refocus()
    }
    function show(t) { tab = t; refocus() }
    function look() { deals.look(true) }
    function reset() { deals.look() }
    function toEnd() {}
    function refocus() { if (view.count) { view.forceActiveFocus(); view.positionViewAtIndex(view.currentIndex, ListView.Contain) } else Nav.first(page); return true }
    // "2 days left", "ends today 17:00"
    function remaining(end, exact) {
        if (!end) return ""
        const now = new Date(), then = new Date(end * 1000)
        const hours = (end * 1000 - now.getTime()) / 3600000
        if (hours < 0) return qsTr("Over")
        const time = exact ? " " + then.toLocaleTimeString(Qt.locale(), Locale.ShortFormat) : ""
        if (then.toDateString() === now.toDateString()) return qsTr("Ends today") + time
        if (then.toDateString() === new Date(now.getFullYear(), now.getMonth(), now.getDate() + 1).toDateString()) return qsTr("Ends tomorrow") + time
        return hours < 24 * 14 ? qsTr("%1 days left").arg(Math.round(hours / 24)) : qsTr("Until %1").arg(Qt.locale().toString(then, "d MMM"))
    }

    Column {
        id: header
        anchors { left: parent.left; leftMargin: 12; top: parent.top; topMargin: Theme.edge; right: tools.left; rightMargin: 16 }
        spacing: 2
        Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Deals"); color: Theme.text; font { family: Theme.font; pixelSize: Theme.textHeadline; weight: Font.Medium } }
        Text {
            width: parent.width
            elide: Text.ElideRight
            text: !Settings.online ? qsTr("Looking things up online is off in Settings")
                : page.deals.looking && !page.view.count ? qsTr("Looking…")
                : page.tab === "free" ? (grid.count === 1 ? qsTr("1 to keep for free") : qsTr("%1 to keep for free").arg(grid.count))
                : page.tab === "wishes" ? (list.count === 1 ? qsTr("1 game") : qsTr("%1 games").arg(list.count)) + (page.deals.hasKey && page.deals.priced ? "  ·  " + qsTr("prices from %1").arg(Theme.moment(page.deals.priced)) : "")
                : !page.deals.hasKey ? "" : packs.count === 1 ? qsTr("1 bundle") : qsTr("%1 bundles").arg(packs.count)
            color: Theme.textMuted
            font { family: Theme.font; pixelSize: Theme.textSmall }
        }
    }
    Row {
        id: tools
        anchors { right: parent.right; rightMargin: Theme.edge; verticalCenter: header.verticalCenter }
        spacing: 8
        Segmented {
            options: [{ label: qsTr("Free now"), value: "free" }, { label: qsTr("Wishlist"), value: "wishes" }, { label: qsTr("Bundles"), value: "bundles" }]
            current: page.tab
            onPicked: v => page.tab = v
        }
        IconButton { icon: Icons.refresh; tip: qsTr("Look again"); opacity: page.deals.looking ? 0.5 : 1; onClicked: if (!page.deals.looking) page.look() }
    }
    Row {
        id: bar
        anchors { left: parent.left; leftMargin: 12; right: parent.right; rightMargin: Theme.edge; top: header.bottom; topMargin: 14 }
        height: 40
        spacing: 8
        Picker { visible: page.tab === "free"; options: page.stores; current: page.store; onPicked: v => page.store = v }
        Button { visible: page.tab === "free"; icon: Settings.freeDlc ? Icons.check : Icons.plus; text: qsTr("Add-ons too"); onClicked: Settings.freeDlc = !Settings.freeDlc }
        Button { id: adder; visible: page.tab === "wishes"; icon: Icons.plus; text: qsTr("Add…"); onClicked: page.addMenu(adder) }
        Picker {
            visible: page.tab === "wishes" && list.count > 1
            options: [{ label: qsTr("Closest to its lowest"), value: "deal" }, { label: qsTr("Cheapest first"), value: "price" }, { label: qsTr("By name"), value: "name" }, { label: qsTr("Added last"), value: "added" }]
            current: page.order
            onPicked: v => page.order = v
        }
        // Both ask for a link wherever their numbers are shown
        Button {
            visible: page.tab === "free"
            kind: "text"; icon: Icons.open; text: "GamerPower.com"
            onClicked: Qt.openUrlExternally("https://www.gamerpower.com")
        }
        Button {
            visible: page.tab === "free"
            kind: "text"; icon: Icons.open; text: "freesteamgames.now"
            onClicked: Qt.openUrlExternally("https://www.freesteamgames.now")
        }
        Button {
            visible: page.tab !== "free" && page.deals.hasKey
            kind: "text"; icon: Icons.open; text: qsTr("Prices by GG.deals")
            onClicked: Qt.openUrlExternally("https://gg.deals")
        }
        Button { visible: page.tab === "wishes" && !page.deals.hasKey && list.count > 0; kind: "text"; icon: Icons.key; text: qsTr("Show prices…"); onClicked: page.settings() }
    }

    component Tag: Rectangle {
        property alias text: words.text
        property color ink: Theme.text
        width: words.implicitWidth + 16
        height: 24
        radius: 12
        color: Theme.tint(Theme.bgDark, 0.85)
        visible: text !== ""
        Text { id: words; anchors.centerIn: parent; color: parent.ink; font { family: Theme.font; pixelSize: Theme.textSmall; weight: Font.Medium } }
    }

    GridView {
        id: grid
        property bool navigable: count > 0 && visible
        onActiveFocusChanged: if (activeFocus) Qt.callLater(page.settle)
        property Item navItem: currentItem
        readonly property int columns: Math.max(1, Math.round((width - 16) / 330))
        visible: page.tab === "free"
        anchors { left: parent.left; leftMargin: 4; right: parent.right; rightMargin: Theme.edge - 8; top: bar.bottom; topMargin: 8; bottom: parent.bottom }
        clip: true
        cellWidth: Math.floor(width / columns)
        cellHeight: Math.round((cellWidth - 16) * 215 / 460) + 66
        topMargin: 8
        bottomMargin: 70
        boundsBehavior: Flickable.StopAtBounds
        highlightMoveDuration: 160
        model: page.free.length // a number, so what has the focus stays
        WheelScroll { flickable: grid }
        function open(i) { Qt.openUrlExternally(page.free[i].url) }
        Keys.onPressed: event => {
            event.accepted = true
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) { if (!event.isAutoRepeat) open(currentIndex) }
            else if (event.key === Qt.Key_Menu && currentItem) page.freeMenu(page.free[currentIndex], currentItem)
            else if (event.key === Qt.Key_Home) currentIndex = 0
            else if (event.key === Qt.Key_End) currentIndex = count - 1
            else if (event.key === Qt.Key_Down && currentIndex + columns >= count && Math.floor(currentIndex / columns) < Math.floor((count - 1) / columns)) currentIndex = count - 1
            else event.accepted = false
        }
        delegate: Item {
            id: cell
            required property int index
            readonly property var offer: page.free[index] ?? ({ title: "" })
            readonly property bool chosen: GridView.isCurrentItem && grid.activeFocus
            width: grid.cellWidth
            height: grid.cellHeight
            NetImage {
                id: picture
                x: 8
                width: parent.width - 16
                height: Math.round(width * 215 / 460)
                source: cell.offer.image ?? ""
                opacity: cell.offer.owned ? 0.45 : 1
                Rectangle { anchors { fill: parent; margins: -4 } radius: Theme.radiusLarge + 4; color: "transparent"; border { width: 2; color: Theme.blue } visible: cell.chosen && Input.device !== "mouse" }
            }
            Tag {
                anchors { left: picture.left; top: picture.top; margins: 10 }
                text: cell.offer.owned ? qsTr("In your library") : page.remaining(cell.offer.end, cell.offer.exact)
                ink: cell.offer.owned ? Theme.green : cell.offer.end && cell.offer.end * 1000 - Date.now() < 48 * 3600000 ? Theme.orange : Theme.text
            }
            Tag { anchors { right: picture.right; top: picture.top; margins: 10 } text: cell.offer.dlc ? qsTr("Add-on") : cell.offer.code ? qsTr("Key") : "" }
            Icon { id: mark; anchors { left: picture.left; leftMargin: 4; top: picture.bottom; topMargin: 14 } path: cell.offer.store ? Theme.sourceIcon(cell.offer.store) : Icons.gift; size: 22; color: Theme.textDim }
            Text { anchors { left: mark.right; leftMargin: 12; right: picture.right; top: picture.bottom; topMargin: 8 } text: cell.offer.title; textFormat: Text.PlainText; color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
            Text {
                anchors { left: mark.right; leftMargin: 12; right: picture.right; top: picture.bottom; topMargin: 27 }
                text: [cell.offer.storeName, cell.offer.base ? qsTr("for %1").arg(cell.offer.base) : "", cell.offer.worth ? qsTr("usually %1").arg(cell.offer.worth) : "",
                       !cell.offer.owned && cell.offer.elsewhere ? qsTr("you have it on %1").arg(Theme.sourceName(cell.offer.elsewhere)) : ""].filter(t => t).join("  ·  ")
                textFormat: Text.PlainText
                color: Theme.textMuted
                elide: Text.ElideRight
                font { family: Theme.font; pixelSize: Theme.textSmall }
            }
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                cursorShape: Qt.PointingHandCursor
                onClicked: event => {
                    grid.currentIndex = cell.index
                    grid.forceActiveFocus()
                    if (event.button === Qt.RightButton) page.freeMenu(cell.offer, cell)
                    else grid.open(cell.index)
                }
            }
        }
    }

    component Rows: ListView {
        id: rows
        property bool navigable: count > 0 && visible
        onActiveFocusChanged: if (activeFocus) Qt.callLater(page.settle)
        property Item navItem: currentItem
        signal chosen(int index, Item item)
        anchors { left: parent.left; leftMargin: 12; right: parent.right; rightMargin: Theme.edge; top: bar.bottom; topMargin: 8; bottom: parent.bottom }
        clip: true
        spacing: 4
        topMargin: 8
        bottomMargin: 70
        boundsBehavior: Flickable.StopAtBounds
        highlightMoveDuration: 160
        WheelScroll { flickable: rows }
        Keys.onPressed: event => {
            event.accepted = true
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space || event.key === Qt.Key_Menu) { if (!event.isAutoRepeat && currentItem) chosen(currentIndex, currentItem) }
            else if (event.key === Qt.Key_PageDown) currentIndex = Math.min(count - 1, currentIndex + 6)
            else if (event.key === Qt.Key_PageUp) currentIndex = Math.max(0, currentIndex - 6)
            else if (event.key === Qt.Key_Home) currentIndex = 0
            else if (event.key === Qt.Key_End) currentIndex = count - 1
            else event.accepted = false
        }
    }
    component RowBack: Rectangle {
        id: back
        property int index
        property ListView of
        readonly property bool current: of.currentIndex === index && of.activeFocus && Input.device !== "mouse"
        anchors.fill: parent
        radius: Theme.radiusLarge
        color: current ? Theme.primaryContainer : area.containsMouse ? Theme.surfaceHigh : Theme.surface
        MouseArea {
            id: area
            anchors.fill: parent
            hoverEnabled: Input.device === "mouse"
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            cursorShape: Qt.PointingHandCursor
            onClicked: { back.of.currentIndex = back.index; back.of.forceActiveFocus(); back.of.chosen(back.index, back) }
        }
    }

    Rows {
        id: list
        visible: page.tab === "wishes"
        model: page.wishes.length
        onChosen: (i, item) => page.wishMenu(page.wishes[i], item)
        delegate: Item {
            id: row
            required property int index
            readonly property var wish: page.wishes[index] ?? ({ name: "", state: "" })
            width: ListView.view.width
            height: 76
            opacity: wish.owned ? 0.6 : 1
            RowBack { id: ground; index: row.index; of: list }
            NetImage { id: thumb; x: 10; anchors.verticalCenter: parent.verticalCenter; width: 120; height: 56; radius: Theme.radiusMedium; source: row.wish.image ?? "" }
            Column {
                anchors { left: thumb.right; leftMargin: 16; right: badge.visible ? badge.left : cost.left; rightMargin: 16; verticalCenter: parent.verticalCenter }
                spacing: 3
                Row {
                    width: parent.width
                    spacing: 8
                    Text { width: Math.min(implicitWidth, parent.width - marks.width - 8); text: row.wish.name; textFormat: Text.PlainText; color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                    Row {
                        id: marks
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        Repeater { model: row.wish.on ?? []; Icon { required property string modelData; path: Theme.sourceIcon(modelData); size: 16; color: Theme.textMuted } }
                    }
                }
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: [row.wish.owned ? qsTr("In your library, from %1").arg(Theme.sourceName(row.wish.owned)) : row.wish.on?.length ? qsTr("Activates on %1").arg(page.either(row.wish.on.map(s => Theme.sourceName(s)))) : "",
                           row.wish.low ? qsTr("lowest so far %1").arg(row.wish.low) : "", row.wish.target > 0 ? qsTr("waiting for %1").arg(row.wish.wanted) : ""].filter(t => t).join("  ·  ")
                        || (!page.deals.hasKey ? "" : row.wish.state === "unknown" ? qsTr("No price known") : page.deals.looking ? qsTr("Asking for its price…") : "")
                    color: ground.current ? Theme.textDim : Theme.textMuted
                    font { family: Theme.font; pixelSize: Theme.textSmall }
                }
            }
            Rectangle {
                id: badge
                anchors { right: cost.left; rightMargin: 18; verticalCenter: parent.verticalCenter }
                visible: !row.wish.owned && !!(row.wish.hit || row.wish.atLow)
                width: said.implicitWidth + 24
                height: 30
                radius: 15
                color: Theme.tint(Theme.green, 0.18)
                Text { id: said; anchors.centerIn: parent; text: row.wish.target > 0 && row.wish.hit ? qsTr("At your price") : qsTr("Lowest so far"); color: Theme.green; font { family: Theme.font; pixelSize: Theme.textSmall; weight: Font.Medium } }
            }
            Column {
                id: cost
                anchors { right: parent.right; rightMargin: 20; verticalCenter: parent.verticalCenter }
                width: Math.max(amount.implicitWidth, shop.visible ? shop.implicitWidth : 0)
                Text { id: amount; anchors.right: parent.right; text: row.wish.price ?? ""; color: Theme.text; font { family: Theme.font; pixelSize: Theme.textTitle; weight: Font.Medium } }
                Text { id: shop; anchors.right: parent.right; visible: !!row.wish.shop; text: qsTr("Key shop"); color: Theme.yellow; font { family: Theme.font; pixelSize: Theme.textSmall } }
            }
        }
    }

    Rows {
        id: packs
        visible: page.tab === "bundles"
        model: page.deals.hasKey ? page.bundles.length : 0
        onChosen: i => page.openBundle(page.bundles[i])
        delegate: Item {
            id: pack
            required property int index
            readonly property var bundle: page.bundles[index] ?? ({ title: "", tiers: [] })
            width: ListView.view.width
            height: 76
            RowBack { id: under; index: pack.index; of: packs }
            ExpressiveShape {
                id: shape
                x: 14
                anchors.verticalCenter: parent.verticalCenter
                width: 48; height: 48
                color: Theme.tint(pack.bundle.wished ? Theme.green : Theme.purple, 0.18)
                lobesA: 8; depthA: 0.09
                Icon { anchors.centerIn: parent; path: pack.bundle.wished ? Icons.heart : Icons.bundle; size: 22; color: pack.bundle.wished ? Theme.green : Theme.purple }
            }
            Column {
                anchors { left: shape.right; leftMargin: 16; right: price.left; rightMargin: 16; verticalCenter: parent.verticalCenter }
                spacing: 3
                Text { width: parent.width; text: pack.bundle.title; textFormat: Text.PlainText; color: Theme.text; elide: Text.ElideRight; font { family: Theme.font; pixelSize: Theme.textBody; weight: Font.Medium } }
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: [pack.bundle.games === 1 ? qsTr("1 game") : qsTr("%1 games").arg(pack.bundle.games), pack.bundle.owned ? qsTr("you have %1").arg(pack.bundle.owned) : "",
                           pack.bundle.wished ? qsTr("%1 on your wishlist").arg(pack.bundle.wished) : "", page.remaining(pack.bundle.end, true)].filter(t => t).join("  ·  ")
                    color: under.current ? Theme.textDim : Theme.textMuted
                    font { family: Theme.font; pixelSize: Theme.textSmall }
                }
            }
            Text { id: price; anchors { right: parent.right; rightMargin: 20; verticalCenter: parent.verticalCenter } text: pack.bundle.tiers.length > 1 ? qsTr("from %1").arg(pack.bundle.from) : pack.bundle.from ?? ""; color: Theme.text; font { family: Theme.font; pixelSize: Theme.textTitle; weight: Font.Medium } }
        }
    }

    Column {
        anchors.centerIn: parent
        width: Math.min(parent.width - 80, 560)
        spacing: 16
        visible: page.view.count === 0 && !page.deals.looking
        Icon { anchors.horizontalCenter: parent.horizontalCenter; path: page.tab === "free" ? Icons.gift : page.tab === "wishes" ? Icons.heart : Icons.bundle; size: 40; color: Theme.textFaint }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: page.tab === "free" ? (page.store !== "" && page.allFree.length ? qsTr("Nothing on %1 is free to keep right now.").arg(page.store) : qsTr("Nothing is free to keep right now, or the lists couldn't be reached."))
                : page.tab === "wishes" ? qsTr("Games you'd like to have go here. Search for one, take over your wishlist from Steam, or paste links to games.")
                                          + (page.deals.hasKey ? "" : " " + qsTr("With a free key from GG.deals you see what they cost, and hear about it when they're cheap."))
                : page.deals.hasKey ? qsTr("There are no bundles right now, or GG.deals couldn't be reached.")
                : qsTr("GG.deals lists the bundles of many shops, and Pelihalli marks which of their games you have already. It needs a free key of your own.")
            color: Theme.textMuted
            wrapMode: Text.Wrap
            lineHeight: 1.3
            font { family: Theme.font; pixelSize: Theme.textBody }
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 8
            Button { id: first; onActiveFocusChanged: if (activeFocus) Qt.callLater(page.settle); visible: page.tab === "wishes"; kind: "filled"; icon: Icons.plus; text: qsTr("Add…"); onClicked: page.addMenu(first) }
            Button { id: setUp; onActiveFocusChanged: if (activeFocus) Qt.callLater(page.settle); visible: page.tab !== "free" && !page.deals.hasKey; icon: Icons.key; text: qsTr("Set up GG.deals"); onClicked: page.settings() }
        }
    }
}
