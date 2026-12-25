pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Switchboard

// A machine's storage (MachineUsage's Storage tab): what Switchboard keeps on its disk, item by
// item (images, build cache, project copies, chats' workspaces, its own files), each with the
// clean-ups the server offers for it. A clean-up asks once more (click again), then runs at
// once: nothing goes to a trash. One the server doesn't offer is shown disabled, its reason
// on hover. Read when the tab opens, after each clean-up and on Refresh; never polled (a scan
// walks every file Switchboard keeps there).
ColumnLayout {
    id: view
    property var machine: null
    property var report: null
    property string err: ""
    property bool loading: false
    property string cleaning: ""   // the item being cleaned ("kind:id"): one at a time
    // the clean-up asking for its second click ("kind:id"), one at a time; a new reading
    // (rows move, go or come) disarms it, so a click can't confirm another item
    property string armed: ""
    readonly property bool outdated: err.startsWith("Update this machine") // (the server's 409 for a machine too old to report)
    onReportChanged: armed = ""
    onLoadingChanged: if (loading) armed = ""
    property string result: ""     // what the last clean-up did
    property bool resultBad: false
    property int gen: 0            // the reads: a newer one wins
    property int epoch: 0          // the machine shown: a clean-up's answer is for it until reset()
    readonly property var r: report || ({ totals: {}, disk: {}, images: [], projects: [], chats: [], other: [], foreign_images: [], build_cache: {} })
    readonly property real actW: 240 // the buttons' column, the same in every section
    readonly property real sizeW: 74
    spacing: 12

    function reset() { gen++; epoch++; report = null; err = ""; loading = false; cleaning = ""; result = ""; armed = "" }
    function load(refresh) {
        if (!machine) return
        const g = ++gen
        loading = true
        backend.request("GET", "/machines/" + encodeURIComponent(machine.id) + "/storage" + (refresh ? "?refresh=1" : ""), null, (e, res) => {
            if (g !== view.gen) return
            view.loading = false
            if (e) { view.err = e.charAt(0).toUpperCase() + e.slice(1) + (e.endsWith(".") ? "" : "."); return }
            view.err = ""
            view.report = res
        })
    }
    function clean(kind, id) {
        if (cleaning !== "" || !machine) return
        cleaning = kind + ":" + id
        result = ""
        const ep = epoch // (not gen: a read meanwhile, e.g. on a tab switch, mustn't leave it "cleaning")
        backend.request("POST", "/machines/" + encodeURIComponent(machine.id) + "/storage/clean", { kind: kind, id: id }, (e, res) => {
            if (ep !== view.epoch) return
            view.cleaning = ""
            if (e === backend.timedOut) { // (the server answers that much later only if it's still at it there)
                view.result = qsTr("Still running on the machine: measure again in a few minutes"); view.resultBad = false
            } else if (e) { view.result = e.charAt(0).toUpperCase() + e.slice(1); view.resultBad = true }
            else if (Number(res.freed || 0) > 0) { view.result = qsTr("Freed %1: %2").arg(view.bytes(res.freed)).arg(res.done); view.resultBad = false }
            else { view.result = String(res.done || "").charAt(0).toUpperCase() + String(res.done || "").slice(1); view.resultBad = false }
            view.load(false)
        })
    }

    // ---- words and numbers ----
    function bytes(n) {
        n = Number(n || 0)
        const units = ["B", "KB", "MB", "GB", "TB", "PB"]
        let i = 0
        while (n >= 1024 && i < units.length - 1) { n /= 1024; i++ }
        return n.toLocaleString(Qt.locale(), 'f', i === 0 || n >= 10 ? 0 : 1) + " " + units[i]
    }
    function ago(iso) {
        if (!iso) return ""
        const s = Math.max(0, (Date.now() - Date.parse(iso)) / 1000)
        if (s < 3600) return qsTr("%n minute(s) ago", "", Math.max(1, Math.round(s / 60)))
        if (s < 86400) return qsTr("%n hour(s) ago", "", Math.round(s / 3600))
        return qsTr("%n day(s) ago", "", Math.round(s / 86400))
    }
    // what a clean-up's second click says: what it means, short (the server's note says more on hover)
    function confirmFor(kind, item) {
        switch (kind) {
        case "image":
            if (!item || !item.current) return qsTr("Remove? Nothing starts from it")
            return item.pulled ? qsTr("Remove? Pulled again next start") : qsTr("Remove? Rebuilt next start (minutes)")
        case "project": return qsTr("Remove? Fetched again next start")
        case "project_cache": return qsTr("Empty? Refilled when needed")
        case "chat_cache": return qsTr("Clear? Made again when needed")
        case "build_cache": return qsTr("Clear? Builds redo their steps")
        case "tidy": return qsTr("Tidy now?")
        case "resource_disk": return item && item.kind === "android" ? qsTr("Free? Installed apps go")
                                   : item && item.kind === "browser" ? qsTr("Free? Sign-ins and downloads go") : qsTr("Free? Images download again")
        case "resource_shared": return item && item.kind === "docker-cache" ? qsTr("Empty? Images download again")
                                     : item && item.kind === "android-emulator" ? Res.sharedRemoveConfirm(item)
                                     : item && item.kind === "android-system" ? qsTr("Remove? Chats' devices on it go too") // (the report doesn't count them)
                                     : qsTr("Remove? Rebuilt on next use (minutes)")
        }
        return qsTr("Confirm")
    }
    readonly property string tidyNote: qsTr("Removes what this machine no longer needs: copies of finished and deleted chats, projects none of whose chats needs them here (their images too), earlier images, the build cache unused for a day, and the stopped Docker, browser and device disks of done chats and of chats idle for a day. What chats here start from stays: their current images, the shared image cache, package caches under their cap.")
    // below the server's floor: 15% of the disk, 5 to 100 GiB (switchboard-core: internal/core/placement.go lowDisk)
    function lowDisk(d) {
        const gib = 1024 * 1024 * 1024
        return d.total > 0 && d.free < Math.min(Math.max(d.total * 0.15, 5 * gib), 100 * gib)
    }
    function freeText(t) {
        if (t.tidy === undefined) // (a server from before totals.tidy)
            return t.reclaimable > 0 ? qsTr("Up to %1 can be freed with the buttons below; everything removed comes back by itself when a chat needs it.").arg(bytes(t.reclaimable))
                                     : qsTr("Nothing to free here now.")
        const more = t.reclaimable > t.tidy ? " " + qsTr("The buttons below free up to %1 in all.").arg(bytes(t.reclaimable)) : ""
        return (t.tidy > 0 ? qsTr("Tidy now frees about %1; what chats start from stays.").arg(bytes(t.tidy))
                           : qsTr("Tidy now has nothing to free.")) + more
    }
    function parts(list) { return list.filter(p => p[1] > 0).map(p => p[0] + " " + bytes(p[1])).join("  ·  ") }
    function stateTint(s) { return s === "running" ? Ui.accent : s === "idle" ? Ui.ok : s === "unknown" || s === "deleted" ? Ui.warn : Ui.muted }
    function stateText(s) {
        return s === "running" ? qsTr("running") : s === "idle" ? qsTr("idle") : s === "done" ? qsTr("done")
             : s === "archived" ? qsTr("archived") : s === "deleted" ? qsTr("deleted") : qsTr("unknown")
    }
    readonly property var segments: [
        { key: "images", label: qsTr("Images"), tint: Ui.accent },
        { key: "build_cache", label: qsTr("Build cache"), tint: Ui.agent },
        { key: "projects", label: qsTr("Projects"), tint: Ui.link },
        { key: "chats", label: qsTr("Chats"), tint: Ui.ok },
        { key: "other", label: qsTr("Other"), tint: Ui.warn },
        // (the palette has no seventh and eighth colour: these two are picked apart from the others,
        // the accent included, whatever it is; HexColors.storageTints. A server from before them: 0)
        { key: "resources", label: qsTr("Docker for agents"), tint: tints.docker },
        { key: "android", label: qsTr("Android devices"), tint: tints.android },
        { key: "browser", label: qsTr("Browser"), tint: tints.browser }
    ]
    readonly property var tints: HexColors.storageTints({ accent: Ui.accent, red: Ui.bad, green: Ui.ok, yellow: Ui.warn, cyan: Ui.link, magenta: Ui.agent, muted: Ui.muted })
    // what agents run beside their chats, kept here (switchboard-core: internal/core/resources.go,
    // storageResources): Docker's disks and VM image, Android's devices, emulator and versions, and
    // the browsers' profiles and root, each in its own section and segment, as on Android
    readonly property var resRows: r.resources || []
    function isAndroid(x) { return String(x.kind).startsWith("android") }
    function isBrowser(x) { return x.kind === "browser" || x.kind === "browser-root" }
    readonly property var dockerRows: resRows.filter(x => !isAndroid(x) && !isBrowser(x))
    readonly property var androidRows: resRows.filter(x => isAndroid(x))
    readonly property var browserRows: resRows.filter(x => isBrowser(x))
    readonly property real androidBytes: { let t = 0; for (const x of androidRows) t += Number(x.size || 0); return t }
    readonly property real browserBytes: { let t = 0; for (const x of browserRows) t += Number(x.size || 0); return t }
    // a segment's bytes: the report's total, but Docker's without Android's and the browsers' (the server counts all as resources)
    function segBytes(key) {
        if (key === "android") return androidBytes
        if (key === "browser") return browserBytes
        if (key === "resources") return Math.max(0, Number(r.totals.resources || 0) - androidBytes - browserBytes)
        return Number(r.totals[key] || 0)
    }
    // the legend's kinds: Docker only from a server that has it (and not where only Android or the browser is), the others where they are
    function segShown(key) {
        if (key === "android") return androidRows.length > 0
        if (key === "browser") return browserRows.length > 0
        if (key === "resources") return r.totals.resources !== undefined && (dockerRows.length > 0 || (androidRows.length === 0 && browserRows.length === 0))
        return true
    }
    // a Docker for agents disk's state (a chat's or the VM image's): the resources' own words, not a chat's
    function resState(s) {
        return s === "ready" ? qsTr("ready") : s === "preparing" ? qsTr("preparing") : s === "starting" ? qsTr("starting")
             : s === "stopped" ? qsTr("stopped") : s === "failed" ? qsTr("failed") : stateText(s)
    }
    function resTint(s) {
        return s === "ready" ? Ui.ok : s === "preparing" || s === "starting" ? Ui.accent : s === "stopped" ? Ui.muted : s === "failed" ? Ui.bad : stateTint(s)
    }
    readonly property real taken: { let t = 0; for (const s of segments) t += segBytes(s.key); return t }

    // ---- a clean-up button: asks once more; disabled with the reason on hover ----
    component CleanButton: Item {
        id: cbw
        property var opt: ({})
        property string kind: ""
        property string itemId: ""
        property string label: ""
        property string icon: "trash-2"
        property string confirmText: view.confirmFor(kind, null)
        readonly property bool armed: btn.armed
        readonly property string key: kind + ":" + itemId
        readonly property bool busy: view.cleaning === key
        objectName: "clean:" + key
        readonly property string tip: cbt.text // (what hovering it says)
        readonly property bool tipShown: cbt.visible
        implicitWidth: btn.implicitWidth
        implicitHeight: 28
        ConfirmButton {
            id: btn
            anchors.fill: parent
            text: cbw.label
            confirmText: cbw.confirmText
            icon: armed ? "" : cbw.icon
            enabled: !!cbw.opt && cbw.opt.ok === true && !view.loading && (view.cleaning === "" || cbw.busy)
            busy: cbw.busy
            onArmedChanged: {
                if (armed) view.armed = cbw.key
                else if (view.armed === cbw.key) view.armed = ""
            }
            onConfirmed: if (view.armed === "" || view.armed === cbw.key) view.clean(cbw.kind, cbw.itemId)
        }
        Connections { // (another item armed, or a new reading: this one asks no more)
            target: view
            function onArmedChanged() { if (view.armed !== cbw.key) btn.armed = false }
        }
        HoverHandler { id: cbh } // (on the wrapper: a disabled button takes no hover)
        ToolTip {
            id: cbt
            visible: cbh.hovered && text !== ""
            delay: 300
            text: !cbw.opt ? "" : cbw.opt.ok ? (cbw.opt.note || "") : (cbw.opt.why_not || "")
            width: Math.min(implicitWidth, 360)
            contentItem: Text { text: cbt.text; textFormat: Text.PlainText; font: cbt.font; wrapMode: Text.Wrap; color: Ui.strong }
        }
    }

    // ---- one row: icon, name and details, chips, size, buttons ----
    component StorageRow: Rectangle {
        id: row
        property string icon: ""
        property string name: ""
        property bool nameMono: false
        property string detail: ""
        property string detail2: ""
        property var chips: [] // [text, tint]
        property real size: 0
        property string sizeTip: ""
        property bool muted: false
        default property alias actions: acts.data
        Layout.fillWidth: true
        implicitHeight: rl.implicitHeight + 14
        radius: Ui.smallRadius
        color: rh.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
        HoverHandler { id: rh }
        RowLayout {
            id: rl
            x: 8; y: 7
            width: parent.width - 16
            spacing: 10
            Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 1; name: row.icon; size: 16; color: row.muted ? Ui.muted : Ui.text }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Item { // the name at its length (or what the chips leave), then the chips
                    Layout.fillWidth: true
                    implicitHeight: Math.max(nameText.implicitHeight, chipRow.implicitHeight)
                    Text {
                        id: nameText
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.max(40, Math.min(implicitWidth, parent.width - (chipRow.width > 0 ? chipRow.width + 6 : 0)))
                        textFormat: Text.PlainText
                        text: row.name
                        color: row.muted ? Ui.secondary : Ui.strong
                        font.pixelSize: Ui.fontSmall + 2
                        font.family: row.nameMono ? Ui.mono : Qt.application.font.family
                        elide: Text.ElideRight
                    }
                    Row {
                        id: chipRow
                        x: nameText.width + 6
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        Repeater {
                            model: row.chips
                            Chip { required property var modelData; text: modelData[0]; tint: modelData[1] }
                        }
                    }
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    visible: text !== ""
                    text: row.detail
                    color: Ui.secondary
                    font.pixelSize: Ui.fontSmall
                    elide: Text.ElideMiddle
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    visible: text !== ""
                    text: row.detail2
                    color: Ui.secondary
                    font.pixelSize: Ui.fontSmall
                    elide: Text.ElideRight
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.alignment: Qt.AlignTop
                Layout.preferredWidth: view.sizeW
                Layout.minimumWidth: view.sizeW // (a long detail shrinks its column, not this one: the sizes line up)
                horizontalAlignment: Text.AlignRight
                text: view.bytes(row.size)
                color: row.muted ? Ui.secondary : Ui.strong
                font.pixelSize: Ui.fontSmall + 1
                font.family: Ui.mono
                HoverHandler { id: sh }
                ToolTip.visible: sh.hovered && row.sizeTip !== ""
                ToolTip.text: row.sizeTip
                ToolTip.delay: 300
            }
            RowLayout {
                id: acts
                Layout.alignment: Qt.AlignTop
                Layout.preferredWidth: view.actW
                Layout.minimumWidth: view.actW
                Layout.maximumWidth: view.actW
                spacing: 4
                layoutDirection: Qt.RightToLeft
            }
        }
    }

    // ---- a section: a title with its total, then a card of rows ----
    component Section: ColumnLayout {
        id: sec
        property string title: ""
        property real total: 0
        property string hint: ""
        default property alias rows: card.data
        Layout.fillWidth: true
        spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Layout.rightMargin: view.actW + 22
            FieldLabel { text: sec.title }
            InfoTip { visible: sec.hint !== ""; text: sec.hint; Layout.topMargin: 7 }
            Item { Layout.fillWidth: true }
            Text { textFormat: Text.PlainText; topPadding: 8; text: view.bytes(sec.total); color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono }
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: card.implicitHeight + 8
            radius: Math.max(Ui.radius, 10)
            color: Ui.surface
            border.color: Ui.line
            ColumnLayout {
                id: card
                x: 4; y: 4
                width: parent.width - 8
                spacing: 0
            }
        }
    }

    // ---- couldn't read it ----
    Rectangle {
        visible: view.err !== ""
        Layout.fillWidth: true
        implicitHeight: errCol.implicitHeight + 28
        radius: Math.max(Ui.radius, 10)
        color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.08)
        border.color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.4)
        ColumnLayout {
            id: errCol
            x: 16; y: 14
            width: parent.width - 32
            spacing: 4
            Text { textFormat: Text.PlainText; text: qsTr("Can't read this machine's storage"); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
            Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: view.err; color: Ui.text; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap }
            // (a tidy-up needs no reading: it still works when measuring doesn't; not on a machine too old for it)
            RowLayout {
                visible: view.report === null && !view.outdated
                Layout.fillWidth: true
                Layout.topMargin: 6
                spacing: 8
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: qsTr("Tidy now still frees what this machine no longer needs.")
                    color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
                }
                CleanButton {
                    kind: "tidy"
                    label: qsTr("Tidy now")
                    icon: "wand-sparkles"
                    opt: ({ ok: true, note: view.tidyNote })
                }
            }
            RowLayout { // (the outcome of that tidy-up, while there's no summary to show it)
                visible: view.report === null && view.result !== ""
                Layout.fillWidth: true
                spacing: 6
                Icon { name: view.resultBad ? "circle-alert" : "circle-check"; size: 14; color: view.resultBad ? Ui.bad : Ui.ok }
                Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: view.result; color: view.resultBad ? Ui.bad : Ui.text; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap }
            }
        }
    }

    // ---- measuring, the first time ----
    RowLayout {
        visible: view.report === null && view.err === ""
        Layout.fillWidth: true
        Layout.topMargin: 30
        Layout.bottomMargin: 30
        spacing: 10
        Item { Layout.fillWidth: true }
        Spinner { running: parent.visible; size: 16 }
        Text { textFormat: Text.PlainText; text: qsTr("Measuring what Switchboard keeps here… (up to a minute on a big machine)"); color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1 }
        Item { Layout.fillWidth: true }
    }

    // ---- the summary: what Switchboard takes, by kind, against the disk ----
    Rectangle {
        visible: view.report !== null
        Layout.fillWidth: true
        implicitHeight: sumCol.implicitHeight + 28
        radius: Math.max(Ui.radius, 10)
        color: Ui.surface
        border.color: Ui.line
        ColumnLayout {
            id: sumCol
            x: 14; y: 14
            width: parent.width - 28
            spacing: 10
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        textFormat: Text.PlainText
                        text: qsTr("Switchboard takes %1").arg(view.bytes(view.taken))
                        color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: view.r.disk.total ? qsTr("%1 free of %2 on %3").arg(view.bytes(view.r.disk.free)).arg(view.bytes(view.r.disk.total)).arg(view.r.disk.path) : ""
                        color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1
                        elide: Text.ElideRight
                    }
                }
                IconButton {
                    icon: "refresh-cw"
                    tip: qsTr("Measure again")
                    enabled: !view.loading && view.cleaning === ""
                    opacity: enabled ? 1 : 0.4
                    onClicked: view.load(true)
                }
                CleanButton {
                    kind: "tidy"
                    label: qsTr("Tidy now")
                    icon: "wand-sparkles"
                    opt: ({ ok: true, note: view.tidyNote })
                }
            }
            // the disk: Switchboard's kinds, then the rest used, then free
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 10
                radius: 5
                color: Ui.line
                clip: true
                Row {
                    anchors.fill: parent
                    Repeater {
                        model: view.segments
                        Rectangle {
                            required property var modelData
                            height: parent.height
                            width: view.r.disk.total ? Math.max(view.segBytes(modelData.key) > 0 ? 2 : 0, parent.width * view.segBytes(modelData.key) / view.r.disk.total) : 0
                            color: modelData.tint
                        }
                    }
                    Rectangle { // everything else on the disk
                        height: parent.height
                        width: view.r.disk.total ? parent.width * Math.max(0, view.r.disk.used - view.taken) / view.r.disk.total : 0
                        color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.45)
                    }
                }
            }
            Flow {
                Layout.fillWidth: true
                spacing: 14
                Repeater {
                    model: view.segments.filter(sg => view.segShown(sg.key)).concat([{ key: "", label: qsTr("Not Switchboard's"), tint: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.45) }])
                    Row {
                        id: legendItem
                        required property var modelData
                        spacing: 6
                        Rectangle { width: 8; height: 8; radius: 4; color: legendItem.modelData.tint; anchors.verticalCenter: parent.verticalCenter }
                        Text {
                            textFormat: Text.PlainText
                            text: legendItem.modelData.key ? legendItem.modelData.label + "  " + view.bytes(view.segBytes(legendItem.modelData.key))
                                                : legendItem.modelData.label + "  " + view.bytes(Math.max(0, (view.r.disk.used || 0) - view.taken))
                            color: Ui.text; font.pixelSize: Ui.fontSmall
                        }
                    }
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: view.report !== null
                text: view.freeText(view.r.totals)
                color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1
                wrapMode: Text.Wrap
            }
            RowLayout { // low on disk
                visible: view.lowDisk(view.r.disk)
                Layout.fillWidth: true
                spacing: 6
                Icon { name: "triangle-alert"; size: 14; color: Ui.warn }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: qsTr("Low on disk: below 15% free (5 to 100 GB), Switchboard tidies this machine at once, and new chats start elsewhere when they can.")
                    color: Ui.warn; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
                }
            }
            RowLayout { // partial
                visible: !!view.r.partial
                Layout.fillWidth: true
                spacing: 6
                Icon { name: "info"; size: 14; color: Ui.muted }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: qsTr("Some folders couldn't be measured in time or read: their sizes are at least these.")
                    color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
                }
            }
            RowLayout { // what the last clean-up did
                visible: view.result !== ""
                Layout.fillWidth: true
                spacing: 6
                Icon { name: view.resultBad ? "circle-alert" : "circle-check"; size: 14; color: view.resultBad ? Ui.bad : Ui.ok }
                Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: view.result; color: view.resultBad ? Ui.bad : Ui.text; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap }
            }
        }
    }

    // ---- images ----
    Section {
        visible: view.report !== null && (view.r.images.length > 0 || view.r.build_cache.size > 0)
        title: qsTr("Images")
        total: Number(view.r.totals.images || 0) + Number(view.r.totals.build_cache || 0)
        hint: qsTr("Sizes are what removing an image frees: the layers no other image shares. Hover a size for the whole image's.")
        Repeater {
            model: view.r.images
            StorageRow {
                id: imageRow
                required property var modelData
                icon: modelData.kind === "base" ? "layers" : "package"
                name: modelData.kind === "base" ? qsTr("Base image") : modelData.project_name || modelData.project
                detail: (modelData.names[0] || qsTr("untagged")) + (modelData.names.length > 1 ? "  +" + (modelData.names.length - 1) : "")
                detail2: modelData.created ? qsTr("built %1").arg(view.ago(modelData.created)) : ""
                chips: [modelData.current ? [qsTr("current"), Ui.accent] : modelData.current_unknown ? [qsTr("unknown"), Ui.warn] : [qsTr("earlier"), Ui.muted]]
                       .concat(modelData.in_use ? [[qsTr("in use"), Ui.ok]] : [])
                size: modelData.unique
                sizeTip: qsTr("%1 with the layers it shares").arg(view.bytes(modelData.size))
                CleanButton { kind: "image"; itemId: imageRow.modelData.id; label: qsTr("Remove"); opt: imageRow.modelData.clean; confirmText: view.confirmFor("image", imageRow.modelData) }
            }
        }
        StorageRow {
            visible: Number(view.r.build_cache.size || 0) > 0
            icon: "box"
            name: qsTr("Build cache")
            detail: qsTr("What image builds left behind (Switchboard's own steps)")
            size: Number(view.r.build_cache.size || 0)
            CleanButton { kind: "build_cache"; label: qsTr("Clear"); icon: "eraser"; opt: view.r.build_cache.clean || ({}) }
        }
    }

    // ---- projects ----
    Section {
        visible: view.report !== null && view.r.projects.length > 0
        title: qsTr("Projects")
        total: Number(view.r.totals.projects || 0)
        hint: view.machine && view.machine.id === "local" ? qsTr("The server's own copies: each project's repositories, memory and package cache.")
                                                          : qsTr("This machine's copies of projects: fetched from the server when a chat of one starts here, so removing one loses nothing.")
        Repeater {
            model: view.r.projects
            StorageRow {
                id: projectRow
                required property var modelData
                readonly property var here: modelData.chats_here || ({})
                icon: "folder"
                name: modelData.name || qsTr("Deleted project")
                muted: !modelData.name
                detail: view.parts([[qsTr("repositories"), (modelData.parts.repos || 0) + (modelData.parts.upstream || 0)], [qsTr("package cache"), modelData.parts.cache],
                                    [qsTr("build"), modelData.parts.build], [qsTr("other"), modelData.parts.other]])
                detail2: [here.running ? qsTr("%n chat(s) running", "", here.running) : "",
                          here.held ? qsTr("%n chat(s) keep a workspace", "", here.held) : "",
                          here.freed ? qsTr("%n finished", "", here.freed) : "",
                          modelData.last_active ? qsTr("last active %1").arg(view.ago(modelData.last_active)) : ""].filter(s => s).join("  ·  ")
                chips: here.running ? [[qsTr("running"), Ui.accent]] : here.held ? [] : modelData.name ? [[qsTr("inactive"), Ui.muted]] : []
                size: modelData.size
                CleanButton { id: rmProject; kind: "project"; itemId: projectRow.modelData.id; label: qsTr("Remove"); opt: projectRow.modelData.clean; visible: !emptyCache.armed }
                CleanButton { id: emptyCache; kind: "project_cache"; itemId: projectRow.modelData.id; label: qsTr("Empty cache"); icon: "eraser"; opt: projectRow.modelData.clean_cache; visible: !rmProject.armed } // (one asks at a time: its question needs the room)
            }
        }
    }

    // ---- chats ----
    Section {
        visible: view.report !== null && view.r.chats.length > 0
        title: qsTr("Chats")
        total: Number(view.r.totals.chats || 0)
        hint: qsTr("Each chat's workspace and home here. Clearing caches removes only what tools make again (motion and recording caches, stills); videos and recordings stay.")
        Repeater {
            model: view.r.chats
            StorageRow {
                id: chatRow
                required property var modelData
                readonly property string pname: { const p = view.r.projects.find(x => x.id === modelData.project); return p ? p.name : "" }
                icon: "message-square"
                name: modelData.title || qsTr("Unknown chat %1").arg(modelData.id)
                muted: modelData.state === "unknown" || modelData.state === "deleted"
                detail: view.parts([[qsTr("work"), modelData.parts.work], [qsTr("caches"), modelData.parts.scratch_cache],
                                    [qsTr("videos"), modelData.parts.renders], [qsTr("home"), modelData.parts.home]])
                detail2: pname
                chips: [[view.stateText(modelData.state), view.stateTint(modelData.state)]]
                size: modelData.size
                CleanButton { kind: "chat_cache"; itemId: chatRow.modelData.id; label: qsTr("Clear caches"); icon: "eraser"; opt: chatRow.modelData.clean_cache }
            }
        }
    }

    // ---- Docker for agents: each chat's VM disk, and the VM image they start from ----
    // ---- Android devices: each chat's device, the emulator and each version (its own section, as on Android) ----
    component ResourceSection: Section {
        id: rsec
        property var entries: [] // (not "rows": Section's own children)
        visible: view.report !== null && entries.length > 0
        total: { let t = 0; for (const x of entries) t += Number(x.size || 0); return t }
        Repeater {
            model: rsec.entries
            StorageRow {
                id: resRow
                required property var modelData
                readonly property bool shared: modelData.clean === "resource_shared"
                readonly property string pname: (backend.projects.find(p => p.id === modelData.project) || {}).name || ""
                icon: cache ? "layers" : shared ? "hard-drive" : Res.kindIcon(modelData.kind)
                readonly property bool cache: modelData.kind === "docker-cache"
                name: shared ? (modelData.kind === "android-system" ? Res.sharedName(modelData.kind, Number(String(modelData.id).replace("android-", "")) || 0) : Res.sharedName(modelData.kind)) : (modelData.title || qsTr("A deleted chat"))
                muted: !shared && modelData.state === "unknown"
                detail: cache ? qsTr("Images agents pulled, shared by this machine's chats")
                      : modelData.kind === "android-emulator" ? qsTr("The emulator and adb, for every version")
                      : modelData.kind === "android-system" ? qsTr("What devices of this version start from")
                      : modelData.kind === "browser-root" ? qsTr("What every browser here runs from, Chrome included")
                      : shared ? qsTr("What chats' Docker VMs start from")
                      : pname
                chips: [[view.resState(modelData.state), view.resTint(modelData.state)]]
                size: modelData.size
                CleanButton {
                    kind: resRow.modelData.clean
                    itemId: resRow.modelData.id
                    label: resRow.cache ? qsTr("Empty") : resRow.shared ? qsTr("Remove") : qsTr("Free")
                    icon: "trash-2"
                    confirmText: view.confirmFor(kind, resRow.modelData)
                    opt: resRow.modelData.clean_option || ({})
                }
            }
        }
    }

    ResourceSection {
        objectName: "storageResources"
        entries: view.dockerRows
        title: qsTr("Docker for agents")
        hint: qsTr("Each chat's Docker disk (its images, volumes and containers) and the VM image they start from. A chat's disk goes when the chat is done or deleted, or after a day stopped.")
    }
    ResourceSection {
        objectName: "storageBrowser"
        entries: view.browserRows
        title: qsTr("Browser")
        hint: qsTr("Each chat's browser profile (its sign-ins, site data and downloads) and the root every browser here runs from. A chat's profile goes when the chat is done or deleted, or after a day stopped.")
    }
    ResourceSection {
        objectName: "storageAndroid"
        entries: view.androidRows
        title: qsTr("Android devices")
        hint: qsTr("Each chat's Android device (its apps and data), the emulator and each Android version's system image and fresh devices. A chat's device goes when the chat is done or deleted, or after a day stopped.")
    }

    // ---- the rest of Switchboard's files, and what isn't Switchboard's ----
    Section {
        visible: view.report !== null && view.r.other.length > 0
        title: qsTr("Switchboard's own files")
        total: Number(view.r.totals.other || 0)
        Repeater {
            model: view.r.other
            StorageRow {
                required property var modelData
                icon: modelData.name === "registry" ? "database" : modelData.name === "blobs" ? "paperclip" : "hard-drive"
                name: modelData.name === "assets" ? qsTr("Runner and image sources") : modelData.name === "registry" ? qsTr("Image registry (what machines pull)")
                    : modelData.name === "blobs" ? qsTr("Attachments and images") : modelData.name === "tmp" ? qsTr("Temporary files")
                    : modelData.name === "update" ? qsTr("Server updates") : modelData.name
                size: modelData.size
            }
        }
    }
    Section {
        visible: view.report !== null && view.r.foreign_images.length > 0
        Layout.bottomMargin: 8
        title: qsTr("Other images on this Docker")
        total: { let t = 0; for (const f of view.r.foreign_images) t += Number(f.size || 0); return t }
        hint: qsTr("Not Switchboard's: shown so you know what else takes room. Switchboard never removes them.")
        Repeater {
            model: view.r.foreign_images
            StorageRow {
                required property var modelData
                icon: "container"
                muted: true
                nameMono: true
                name: modelData.names[0] || ""
                detail: modelData.names.length > 1 ? modelData.names.slice(1).join(", ") : ""
                size: modelData.size
            }
        }
    }
}
