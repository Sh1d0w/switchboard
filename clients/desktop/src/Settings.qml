import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Settings: model providers, Git connections (GitHub App, GitLab token), usage, and the
// server this app uses with the other devices allowed to use it.
Sheet {
    id: dlg
    title: qsTr("Settings")
    property int tab: 0
    property string testing: ""
    property string err: ""
    property bool busy: false
    property string kind: "openai-compatible" // the provider being added
    property var usage: []
    property int usageDays: 30
    readonly property var kinds: [
        { id: "openai-compatible", name: qsTr("Self-hosted"), hint: qsTr("Any server with an OpenAI-compatible API, such as one you run on your own hardware. The key is optional."), url: "" },
        { id: "anthropic", name: qsTr("Anthropic"), hint: qsTr("Claude models with an API key from the Claude Console (your plan's API credits apply)."), url: "https://platform.claude.com/settings/keys" },
        { id: "openai", name: qsTr("OpenAI"), hint: qsTr("GPT and o-series models with an API key from the OpenAI platform."), url: "https://platform.openai.com/api-keys" },
        { id: "google", name: qsTr("Google"), hint: qsTr("Gemini models with an API key from Google AI Studio."), url: "https://aistudio.google.com/apikey" }
    ]
    readonly property var kindInfo: kinds.find(k => k.id === kind)
    property string priceFor: ""   // the model whose prices are being edited
    readonly property var priceModel: priceFor ? (backend.models.find(m => m.id === priceFor) || null) : null
    property var prices: ({})
    function editPrices(m) {
        if (priceFor === m.id) { priceFor = ""; return }
        prices = { in: m.caps.price_in ? String(m.caps.price_in) : "", out: m.caps.price_out ? String(m.caps.price_out) : "",
                   cached: m.caps.price_cached ? String(m.caps.price_cached) : "", ctx: m.caps.context_user ? String(m.caps.context_user) : "" }
        priceFor = m.id
    }
    property bool owner: false     // this app holds the server's own token
    property var devices: []
    property var added: null       // the device just added: its token is shown once
    property bool connecting: false
    // setting the server up again from here, so this app can manage it
    property bool adminSetup: false
    readonly property bool adminSettingUp: adminSetup && hostSetup.state !== "idle"
    Connections {
        target: hostSetup
        function onFinished(result) {
            if (dlg.adminSetup && result.url) { adminDone.result = result; adminDone.start() }
        }
    }
    Timer { // a moment to see it's done, then the app restarts on its new token
        id: adminDone
        property var result: ({})
        interval: 1400
        onTriggered: backend.connectTo(result.url, result.token, (e) => { dlg.err = e || ""; hostSetup.cancel(); dlg.adminSetup = false })
    }
    // the server's host name, which is usually how SSH reaches it on the tailnet too
    function serverHost() {
        const m = backend.serverUrl.match(/^https?:\/\/([^/:]+)/)
        return m && backend.remoteServer ? m[1] : ""
    }
    property var memSearch: ({})
    property bool memBusy: false
    function loadMemSearch() { backend.request("GET", "/memory-search", null, (e, r) => dlg.memSearch = e ? {} : r) }
    Timer { // follow the background embedding while it runs
        interval: 3000
        repeat: true
        running: dlg.opened && dlg.tab === 0 && !!dlg.memSearch.embedding_model && (dlg.memSearch.embedded || 0) < (dlg.memSearch.chunks || 0)
        onTriggered: dlg.loadMemSearch()
    }
    function openTab(i) { tab = i; err = ""; added = null; backend.loadConnections(); if (i === 0) loadMemSearch(); if (i === 2) loadUsage(); if (i === 3 || i === 4) loadDevices(); open() }
    function loadDevices() {
        backend.request("GET", "/whoami", null, (e, r) => {
            dlg.owner = !e && r.owner
            if (dlg.owner) backend.request("GET", "/devices", null, (e2, ds) => dlg.devices = e2 ? [] : ds)
        })
    }
    function loadUsage() {
        backend.request("GET", "/usage?days=" + usageDays, null, (e, r) => { dlg.usage = e ? [] : r; if (e) dlg.err = e })
    }
    function tokens(n) { return n >= 999500 ? (n / 1e6).toLocaleString(Qt.locale(), 'f', 1) + "M" : n >= 1e3 ? Math.round(n / 1e3) + "k" : String(n) }
    function money(v) { return v > 0 && v < 0.01 ? "<$0.01" : "$" + v.toLocaleString(Qt.locale(), 'f', 2) }
    width: Math.min(680, (parent ? parent.width : 800) - 60)
    fixedHeight: 680
    onTabChanged: scrollToTop()

    // tabs
    Row {
        spacing: 4
        Layout.bottomMargin: 6
        Repeater {
            model: [qsTr("Models"), qsTr("Git connections"), qsTr("Usage"), qsTr("Devices"), qsTr("Machines")]
            delegate: Rectangle {
                required property int index
                required property string modelData
                width: tl.implicitWidth + 28; height: 32
                radius: 16
                color: dlg.tab === index ? Ui.accentSoft : tHover.hovered ? Ui.selection : "transparent"
                border.color: dlg.tab === index ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.5) : Ui.line
                Behavior on color { ColorAnimation { duration: Ui.fast } }
                Text { textFormat: Text.PlainText; id: tl; anchors.centerIn: parent; text: modelData; color: dlg.tab === index ? Ui.accent : Ui.text; font.pixelSize: Ui.fontBody }
                HoverHandler { id: tHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: { dlg.tab = index; dlg.err = ""; if (index === 0) dlg.loadMemSearch(); if (index === 2) dlg.loadUsage(); if (index === 3 || index === 4) dlg.loadDevices() } }
            }
        }
    }

    // ===== Models =====
    Text {
        textFormat: Text.PlainText
        visible: dlg.tab === 0
        Layout.fillWidth: true
        text: qsTr("Your own model servers and vendors' APIs. Keys stay on the Switchboard machine: agent containers reach models only through Switchboard, which adds the key.")
        color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
    }
    Repeater {
        model: dlg.tab === 0 ? backend.providers : []
        delegate: Rectangle {
            id: card
            required property var modelData
            Layout.fillWidth: true
            implicitHeight: pcol.implicitHeight + 24
            radius: Math.max(Ui.radius, 10)
            color: Ui.surface
            border.color: Ui.line
            ColumnLayout {
                id: pcol
                x: 14; y: 12
                width: parent.width - 28
                spacing: 6
                RowLayout {
                    Layout.fillWidth: true
                    Text { textFormat: Text.PlainText; text: card.modelData.name; color: Ui.strong; font.pixelSize: Ui.fontBody + 1; font.weight: Font.DemiBold }
                    Chip { text: (dlg.kinds.find(k => k.id === card.modelData.kind) || dlg.kinds[0]).name }
                    Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: card.modelData.base_url; color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono; elide: Text.ElideMiddle }
                    Chip { text: card.modelData.has_key ? qsTr("key set") : qsTr("no key") }
                    IconButton { glyph: "↻"; tip: qsTr("Refresh models"); onClicked: backend.request("POST", "/providers/" + card.modelData.id + "/refresh", null, () => backend.refresh()) }
                    IconButton { glyph: "✕"; tip: qsTr("Remove"); tint: Ui.bad; onClicked: backend.request("DELETE", "/providers/" + card.modelData.id, null, () => backend.refresh()) }
                }
                Repeater {
                    model: backend.models.filter(m => m.provider_id === card.modelData.id)
                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 6
                        Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: modelData.name; color: Ui.text; font.pixelSize: Ui.fontBody; elide: Text.ElideRight }
                        Chip { visible: modelData.caps.tools !== undefined; text: modelData.caps.tools ? qsTr("tools ✓") : qsTr("tools ✕"); tint: modelData.caps.tools ? Ui.ok : Ui.warn }
                        Chip { visible: modelData.caps.vision !== undefined; text: modelData.caps.vision ? qsTr("vision ✓") : qsTr("vision ✕"); tint: modelData.caps.vision ? Ui.ok : Ui.muted }
                        Chip { visible: modelData.caps.reasoning === true; text: qsTr("reasoning") }
                        Chip { // context size: what agents work within before compacting
                            readonly property int ctx: modelData.caps.context_user || modelData.caps.context || 0
                            text: ctx ? qsTr("%1 ctx").arg(ctx >= 1e6 ? (ctx / 1e6).toLocaleString(Qt.locale(), 'f', 1) + "M" : Math.round(ctx / 1000) + "k") : qsTr("ctx ?")
                            tint: ctx ? Ui.muted : Ui.warn
                            clickable: true
                            onClicked: dlg.editPrices(modelData)
                        }
                        IconButton {
                            glyph: "$"
                            active: dlg.priceFor === modelData.id || (modelData.caps.price_in || 0) + (modelData.caps.price_out || 0) > 0
                            tip: (modelData.caps.price_in || modelData.caps.price_out)
                                 ? qsTr("Prices: $%1 in / $%2 out per million tokens").arg(modelData.caps.price_in || 0).arg(modelData.caps.price_out || 0)
                                 : qsTr("Set prices, for the cost in Usage")
                            onClicked: dlg.editPrices(modelData)
                        }
                        PrimaryButton {
                            text: modelData.tested ? qsTr("Re-test") : qsTr("Test")
                            quiet: true
                            implicitHeight: 26
                            busy: dlg.testing === modelData.id
                            onClicked: {
                                dlg.testing = modelData.id
                                backend.request("POST", "/models/test", { id: modelData.id }, (e) => { dlg.testing = ""; dlg.err = e || ""; backend.refresh() })
                            }
                        }
                    }
                }
                RowLayout { // prices of the model whose $ was clicked
                    visible: dlg.priceModel !== null && dlg.priceModel.provider_id === card.modelData.id
                    Layout.fillWidth: true
                    spacing: 8
                    Text { textFormat: Text.PlainText; text: dlg.priceModel ? dlg.priceModel.name : ""; color: Ui.muted; font.pixelSize: Ui.fontSmall; Layout.fillWidth: true; elide: Text.ElideRight }
                    Field {
                        Layout.preferredWidth: 110
                        placeholderText: dlg.priceModel && dlg.priceModel.caps.context ? qsTr("ctx %1").arg(dlg.priceModel.caps.context) : qsTr("context size")
                        text: dlg.prices.ctx || ""
                        onTextEdited: dlg.prices.ctx = text
                        validator: RegularExpressionValidator { regularExpression: /^\d{0,8}$/ }
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Context size in tokens; empty uses what the endpoint reports. Agents summarise the conversation before reaching it.")
                    }
                    Text { textFormat: Text.PlainText; text: qsTr("$ / M tokens:"); color: Ui.muted; font.pixelSize: Ui.fontSmall }
                    Repeater {
                        model: [[qsTr("input"), "in"], [qsTr("cached"), "cached"], [qsTr("output"), "out"]]
                        Field {
                            required property var modelData
                            Layout.preferredWidth: 86
                            placeholderText: modelData[0]
                            text: dlg.prices[modelData[1]] || ""
                            onTextEdited: dlg.prices[modelData[1]] = text
                            validator: RegularExpressionValidator { regularExpression: /^\d{0,5}([.,]\d{0,4})?$/ }
                        }
                    }
                    PrimaryButton {
                        text: qsTr("Save")
                        quiet: true
                        onClicked: {
                            const n = (v) => Number(String(v || "0").replace(",", ".")) || 0
                            backend.request("PATCH", "/models/" + dlg.priceFor, { price_in: n(dlg.prices.in), price_out: n(dlg.prices.out), price_cached: n(dlg.prices.cached),
                                                                                 context: Math.round(n(dlg.prices.ctx)) },
                                            (e) => { dlg.err = e || ""; if (!e) { dlg.priceFor = ""; backend.refresh() } })
                        }
                    }
                }
            }
        }
    }
    FieldLabel { visible: dlg.tab === 0; text: qsTr("Memory search") }
    Text {
        textFormat: Text.PlainText
        visible: dlg.tab === 0
        Layout.fillWidth: true
        text: qsTr("Agents always search project memory by keywords. Pick an embedding model to also search by meaning; any provider that serves embeddings works.")
        color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
    }
    RowLayout {
        visible: dlg.tab === 0
        Layout.fillWidth: true
        spacing: 8
        Select {
            id: embModel
            Layout.fillWidth: true
            readonly property var ids: [""].concat(backend.models.map(m => m.id))
            model: [qsTr("Keywords only")].concat(backend.models.map(m => backend.modelLabel(m.id)))
            currentIndex: Math.max(0, ids.indexOf(dlg.memSearch.embedding_model || ""))
        }
        PrimaryButton {
            text: qsTr("Use")
            quiet: true
            busy: dlg.memBusy
            enabled: embModel.ids[embModel.currentIndex] !== (dlg.memSearch.embedding_model || "")
            onClicked: {
                dlg.memBusy = true
                backend.request("PUT", "/memory-search", { embedding_model: embModel.ids[embModel.currentIndex] }, (e) => {
                    dlg.memBusy = false
                    dlg.err = e || ""
                    dlg.loadMemSearch()
                })
            }
        }
    }
    Text {
        textFormat: Text.PlainText
        visible: dlg.tab === 0 && !!dlg.memSearch.embedding_model
        text: qsTr("%1 of %2 memory passages embedded").arg(dlg.memSearch.embedded || 0).arg(dlg.memSearch.chunks || 0)
        color: Ui.muted; font.pixelSize: Ui.fontSmall
    }
    FieldLabel { visible: dlg.tab === 0; text: qsTr("Add a provider") }
    RowLayout { // what kind
        visible: dlg.tab === 0
        Layout.fillWidth: true
        spacing: 6
        Repeater {
            model: dlg.kinds
            Rectangle {
                required property var modelData
                readonly property bool on: dlg.kind === modelData.id
                Layout.fillWidth: true
                implicitHeight: 36
                radius: Math.max(Ui.smallRadius, 8)
                color: on ? Ui.accentSoft : kh.hovered ? Ui.selection : Ui.surface
                border.color: on ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.6) : Ui.line
                Behavior on color { ColorAnimation { duration: Ui.fast } }
                Text { textFormat: Text.PlainText; anchors.centerIn: parent; text: modelData.name; color: on ? Ui.accent : Ui.text; font.pixelSize: Ui.fontBody; font.weight: on ? Font.DemiBold : Font.Normal }
                HoverHandler { id: kh; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: { dlg.kind = modelData.id; if (!pname.text || dlg.kinds.some(k => k.name === pname.text)) pname.text = modelData.id === "openai-compatible" ? "" : modelData.name } }
            }
        }
    }
    RowLayout {
        visible: dlg.tab === 0
        Layout.fillWidth: true
        spacing: 8
        Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: dlg.kindInfo.hint; color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap }
        PrimaryButton {
            visible: dlg.kindInfo.url !== ""
            quiet: true
            text: qsTr("Get a key ↗")
            onClicked: backend.openLink(dlg.kindInfo.url)
        }
    }
    RowLayout {
        visible: dlg.tab === 0
        Layout.fillWidth: true
        spacing: 8
        Field { id: pname; Layout.preferredWidth: 140; placeholderText: qsTr("Name") }
        Field { id: purl; visible: dlg.kind === "openai-compatible"; Layout.fillWidth: true; placeholderText: qsTr("Address, e.g. http://host:port/v1") }
        Field {
            id: pkey
            visible: dlg.kind !== "openai-compatible"
            Layout.fillWidth: true
            placeholderText: qsTr("API key")
            echoMode: TextInput.Password
        }
    }
    RowLayout {
        visible: dlg.tab === 0
        Layout.fillWidth: true
        spacing: 8
        Field {
            id: pkeyOpt
            visible: dlg.kind === "openai-compatible"
            Layout.fillWidth: true
            placeholderText: qsTr("API key (optional)")
            echoMode: TextInput.Password
        }
        Item { visible: dlg.kind !== "openai-compatible"; Layout.fillWidth: true }
        PrimaryButton {
            text: qsTr("Add provider")
            busy: dlg.busy
            enabled: pname.text.trim() !== "" && (dlg.kind === "openai-compatible" ? /^https?:\/\//.test(purl.text.trim()) : pkey.text.trim() !== "")
            onClicked: {
                dlg.busy = true
                const compat = dlg.kind === "openai-compatible"
                backend.request("POST", "/providers", { name: pname.text.trim(), kind: dlg.kind, base_url: compat ? purl.text.trim() : "",
                                                        api_key: (compat ? pkeyOpt.text : pkey.text).trim() }, (e, r) => {
                    dlg.busy = false
                    dlg.err = e || (r && r.warning) || ""
                    if (!e) { pname.text = ""; purl.text = ""; pkey.text = ""; pkeyOpt.text = ""; backend.refresh() }
                })
            }
        }
    }

    // ===== Usage =====
    RowLayout {
        visible: dlg.tab === 2
        Layout.fillWidth: true
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: qsTr("Tokens per project and model, as the providers reported them for every request. Costs use the prices a model had when it was used ($ next to a model).")
            color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
        }
        Repeater {
            model: [1, 7, 30]
            Chip {
                required property int modelData
                text: modelData === 1 ? qsTr("today") : qsTr("%1 days").arg(modelData)
                filled: dlg.usageDays === modelData
                tint: filled ? Ui.accent : Ui.muted
                clickable: true
                onClicked: { dlg.usageDays = modelData; dlg.loadUsage() }
            }
        }
    }
    Repeater {
        model: dlg.tab === 2 ? dlg.usage : []
        RowLayout {
            required property var modelData
            Layout.fillWidth: true
            spacing: 10
            Text {
                textFormat: Text.PlainText
                Layout.preferredWidth: 150
                text: (backend.projects.find(p => p.id === modelData.project_id) || { name: modelData.project_id }).name
                color: Ui.strong; font.pixelSize: Ui.fontBody; elide: Text.ElideRight
            }
            Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: (backend.models, backend.providers, backend.modelLabel(modelData.model_id)); color: Ui.text; font.pixelSize: Ui.fontSmall + 1; elide: Text.ElideRight }
            Text {
                textFormat: Text.PlainText
                text: qsTr("%1 in · %2 cached · %3 out").arg(dlg.tokens(modelData.input + modelData.cache_write)).arg(dlg.tokens(modelData.cached)).arg(dlg.tokens(modelData.output))
                color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono
            }
            Text {
                textFormat: Text.PlainText
                Layout.preferredWidth: 70
                horizontalAlignment: Text.AlignRight
                text: modelData.cost > 0 ? dlg.money(modelData.cost) : "—"
                color: modelData.cost > 0 ? Ui.strong : Ui.muted; font.pixelSize: Ui.fontBody; font.family: Ui.mono
            }
        }
    }
    RowLayout {
        visible: dlg.tab === 2 && dlg.usage.length > 0
        Layout.fillWidth: true
        Item { Layout.fillWidth: true }
        Text {
            textFormat: Text.PlainText
            readonly property real total: dlg.usage.reduce((s, u) => s + u.cost, 0)
            text: qsTr("Total: %1").arg(total > 0 ? dlg.money(total) : qsTr("no priced usage"))
            color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
        }
    }
    Text {
        textFormat: Text.PlainText
        visible: dlg.tab === 2 && dlg.usage.length === 0
        Layout.fillWidth: true
        Layout.topMargin: 20
        horizontalAlignment: Text.AlignHCenter
        text: qsTr("No usage in this period yet.")
        color: Ui.muted; font.pixelSize: Ui.fontBody
    }

    // ===== Devices =====
    Rectangle {
        visible: dlg.tab === 3
        Layout.fillWidth: true
        implicitHeight: srv.implicitHeight + 24
        radius: Math.max(Ui.radius, 10)
        color: Ui.surface
        border.color: Ui.line
        RowLayout {
            id: srv
            x: 14; y: 12
            width: parent.width - 28
            spacing: 10
            Rectangle { width: 8; height: 8; radius: 4; color: backend.connected ? Ui.ok : Ui.bad }
            Column {
                Layout.fillWidth: true
                Text { textFormat: Text.PlainText; text: backend.remoteServer ? qsTr("Connected to a server") : qsTr("Connected to this machine's server"); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                Text { textFormat: Text.PlainText; text: backend.serverUrl; color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
            }
            PrimaryButton { visible: backend.remoteServer; quiet: true; text: qsTr("Use this machine instead"); onClicked: backend.useThisMachine() }
        }
    }
    Text {
        visible: dlg.tab === 3
        Layout.fillWidth: true
        text: qsTr("Everything (projects, chats, memory, settings) lives on the server, so every app connected to it shows the same and you continue where you left off. Other devices reach it over your tailnet; add each one here.")
        textFormat: Text.PlainText
        color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
    }
    FieldLabel { visible: dlg.tab === 3 && dlg.owner; text: qsTr("Devices that can use this server") }
    Repeater {
        model: dlg.tab === 3 && dlg.owner ? dlg.devices : []
        RowLayout {
            required property var modelData
            Layout.fillWidth: true
            spacing: 10
            Text { textFormat: Text.PlainText; text: "▢"; color: Ui.muted; font.pixelSize: 13 }
            Text { Layout.fillWidth: true; text: modelData.name; color: Ui.text; font.pixelSize: Ui.fontBody; elide: Text.ElideRight; textFormat: Text.PlainText }
            Chip { visible: modelData.admin; text: qsTr("manages the server"); tint: Ui.accent }
            Text {
                textFormat: Text.PlainText
                text: modelData.last_seen ? qsTr("last used %1").arg(new Date(modelData.last_seen).toLocaleString(Qt.locale(), Locale.ShortFormat)) : qsTr("not used yet")
                color: Ui.muted; font.pixelSize: Ui.fontSmall
            }
            ConfirmButton { text: qsTr("Revoke"); confirmText: qsTr("Revoke?"); onConfirmed: backend.request("DELETE", "/devices/" + modelData.id, null, (e) => { dlg.err = e || ""; dlg.loadDevices() }) }
        }
    }
    RowLayout {
        visible: dlg.tab === 3 && dlg.owner && !dlg.added
        Layout.fillWidth: true
        spacing: 8
        Field { id: dname; Layout.fillWidth: true; placeholderText: qsTr("Device name") }
        PrimaryButton {
            text: qsTr("Add device")
            enabled: dname.text.trim() !== ""
            onClicked: backend.request("POST", "/devices", { name: dname.text.trim() }, (e, r) => {
                dlg.err = e || ""
                if (!e) { dlg.added = r; dname.text = ""; dlg.loadDevices() }
            })
        }
    }
    Rectangle { // the new device's details, shown once
        visible: dlg.tab === 3 && dlg.added !== null
        Layout.fillWidth: true
        implicitHeight: addedCol.implicitHeight + 24
        radius: Math.max(Ui.radius, 10)
        color: Ui.accentSoft
        border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.5)
        ColumnLayout {
            id: addedCol
            x: 14; y: 12
            width: parent.width - 28
            spacing: 8
            Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: qsTr("In the Switchboard app on “%1”, open Settings → Devices → Connect to a server, and enter:").arg(dlg.added ? dlg.added.device.name : ""); color: Ui.strong; font.pixelSize: Ui.fontBody; wrapMode: Text.Wrap }
            Repeater {
                model: dlg.added ? [[qsTr("Server"), dlg.added.url], [qsTr("Token"), dlg.added.token]] : []
                RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    Text { textFormat: Text.PlainText; Layout.preferredWidth: 60; text: modelData[0]; color: Ui.muted; font.pixelSize: Ui.fontSmall }
                    Field { Layout.fillWidth: true; text: modelData[1]; readOnly: true; selectByMouse: true; font.family: Ui.mono; font.pixelSize: Ui.fontSmall }
                    IconButton { glyph: "⧉"; tip: qsTr("Copy"); onClicked: { clip.text = modelData[1]; clip.selectAll(); clip.copy() } }
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: dlg.added && dlg.added.url.indexOf("127.0.0.1") >= 0
                text: qsTr("This server only knows its local address. Start it with PUBLIC_URL=https://<this machine>.<tailnet>.ts.net (make start) so devices get the tailnet address.")
                color: Ui.warn; font.pixelSize: Ui.fontSmall; wrapMode: Text.Wrap
            }
            Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: qsTr("The token is shown only now."); color: Ui.muted; font.pixelSize: Ui.fontSmall }
            PrimaryButton { quiet: true; text: qsTr("Done"); onClicked: dlg.added = null }
        }
    }
    TextEdit { id: clip; visible: false }
    // an app connected with a plain device token can use the server but not manage it
    FieldLabel { visible: dlg.tab === 3 && !dlg.owner && backend.remoteServer && !dlg.adminSettingUp; text: qsTr("Manage this server from this app") }
    Text {
        visible: dlg.tab === 3 && !dlg.owner && backend.remoteServer && !dlg.adminSettingUp
        Layout.fillWidth: true
        text: qsTr("This app can use the server but not manage it: add machines, or devices. Set the server up again from here, over SSH: what's already there stays as it is, the server is brought up to date, and this app gets a token that can manage it.")
        textFormat: Text.PlainText
        color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
    }
    RowLayout {
        visible: dlg.tab === 3 && !dlg.owner && backend.remoteServer && !dlg.adminSettingUp
        Layout.fillWidth: true
        spacing: 8
        Field { id: adminSsh; Layout.fillWidth: true; placeholderText: qsTr("SSH address, like user@host"); text: dlg.serverHost() }
        PrimaryButton {
            text: qsTr("Set it up")
            enabled: adminSsh.text.trim() !== "" && hostSetup.state === "idle"
            onClicked: { dlg.err = ""; dlg.adminSetup = true; hostSetup.setupServer(adminSsh.text.trim(), backend.deviceName()); Qt.callLater(dlg.scrollToEnd) }
        }
    }
    SetupProgress {
        visible: dlg.tab === 3 && dlg.adminSettingUp
        Layout.fillWidth: true
        title: qsTr("Setting up the server again")
        target: adminSsh.text.trim()
        onBack: { hostSetup.cancel(); dlg.adminSetup = false }
    }
    FieldLabel { visible: dlg.tab === 3; text: qsTr("Connect this app to another server") }
    RowLayout {
        visible: dlg.tab === 3
        Layout.fillWidth: true
        spacing: 8
        Field { id: curl; Layout.fillWidth: true; placeholderText: "https://box.your-tailnet.ts.net" }
        Field { id: ctok; Layout.preferredWidth: 200; placeholderText: qsTr("Device token"); echoMode: TextInput.Password }
        PrimaryButton {
            text: qsTr("Connect")
            busy: dlg.connecting
            enabled: curl.text.trim() !== "" && ctok.text.trim() !== ""
            onClicked: {
                dlg.connecting = true
                // on success the app restarts on the new server
                backend.connectTo(curl.text, ctok.text, (e) => { dlg.connecting = false; dlg.err = e })
            }
        }
    }

    // ===== Machines =====
    MachinesPane {
        id: machinesPane
        // the setup's progress comes into view as it starts
        onSettingUpChanged: if (settingUp) Qt.callLater(dlg.scrollToEnd)
        visible: dlg.tab === 4
        Layout.fillWidth: true
        owner: dlg.owner
    }

    // ===== Git connections =====
    GitConnections {
        visible: dlg.tab === 1
        Layout.fillWidth: true
    }

    Text { textFormat: Text.PlainText; visible: dlg.err !== ""; text: dlg.err; color: Ui.bad; font.pixelSize: Ui.fontSmall; Layout.fillWidth: true; wrapMode: Text.Wrap }

    footer: [ Item { Layout.fillWidth: true }, PrimaryButton { text: qsTr("Done"); quiet: true; onClicked: dlg.close() } ]
}
