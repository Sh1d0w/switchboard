import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Settings: model providers, Git connections (GitHub App, GitLab token) and the repository
// policy, usage, the server this app uses (its version, and changing it), and the machines
// chats run on.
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
        { id: "google", name: qsTr("Google"), hint: qsTr("Gemini models with an API key from Google AI Studio."), url: "https://aistudio.google.com/apikey" },
        { id: "openrouter", name: qsTr("OpenRouter"), hint: "", url: "" } // its own guided setup (OpenRouterConnect)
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
    property var memSearch: ({})
    property bool memBusy: false
    function loadMemSearch() { backend.request("GET", "/memory-search", null, (e, r) => dlg.memSearch = e ? {} : r) }
    Timer { // follow the background embedding while it runs
        interval: 3000
        repeat: true
        running: dlg.opened && dlg.tab === 0 && !!dlg.memSearch.embedding_model && (dlg.memSearch.embedded || 0) < (dlg.memSearch.chunks || 0)
        onTriggered: dlg.loadMemSearch()
    }
    function openTab(i) { tab = i; err = ""; backend.loadConnections(); if (i === 1) repoPolicy.load(); if (i === 0) loadMemSearch(); if (i === 2) loadUsage(); if (i === 3) backend.loadServer(); if (i === 5) loadRetention(); if (i === 7) webSearchPane.load(); open() }
    // archived chats are deleted on their own after this many days (0: never)
    property int retention: 0
    readonly property var retentionDays: [0, 7, 14, 30, 90]
    function loadRetention() {
        backend.request("GET", "/settings/retention", null, (e, r) => {
            if (e) { dlg.err = e; return }
            dlg.retention = r.days || 0
            showRetention()
        })
    }
    // the selector (and a custom number) as saved
    function showRetention() {
        const i = retentionDays.indexOf(retention)
        retSel.currentIndex = i >= 0 ? i : retentionDays.length // custom
        retCustom.text = i >= 0 ? "" : String(retention)
    }
    function saveRetention(days) {
        backend.request("PUT", "/settings/retention", { days: days }, (e) => {
            dlg.err = e || ""
            if (e) { dlg.showRetention(); return } // back to what's saved
            dlg.retention = days
            backend.toast(days === 0 ? qsTr("Archived chats stay until you delete them")
                                     : qsTr("Archived chats are deleted after %1 days").arg(days))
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

    // tabs (they wrap rather than widen the sheet)
    Flow {
        spacing: 4
        Layout.fillWidth: true
        Layout.bottomMargin: 6
        Repeater {
            model: [qsTr("Models"), qsTr("Git connections"), qsTr("Usage"), qsTr("Server"), qsTr("Machines"), qsTr("Chat"), qsTr("Backups"), qsTr("Web search")]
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
                TapHandler { onTapped: { dlg.tab = index; dlg.err = ""; if (index === 1) repoPolicy.load(); if (index === 0) dlg.loadMemSearch(); if (index === 2) dlg.loadUsage(); if (index === 3) backend.loadServer(); if (index === 5) dlg.loadRetention(); if (index === 7) webSearchPane.load() } }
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
                    PrimaryButton { // OpenRouter: the models are picked from its catalog
                        visible: card.modelData.kind === "openrouter"
                        text: qsTr("Choose models")
                        icon: "list-checks"
                        quiet: true
                        implicitHeight: 28
                        onClicked: orModels.show(card.modelData.id)
                    }
                    IconButton { icon: "refresh-cw"; tip: qsTr("Refresh models"); onClicked: backend.request("POST", "/providers/" + card.modelData.id + "/refresh", null, () => backend.refresh()) }
                    IconButton { icon: "trash-2"; tip: qsTr("Remove"); tint: Ui.bad; onClicked: backend.request("DELETE", "/providers/" + card.modelData.id, null, () => backend.refresh()) }
                }
                Repeater {
                    model: backend.models.filter(m => m.provider_id === card.modelData.id)
                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 6
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            // OpenRouter's ids say less than its names ("Anthropic: Claude Opus 5.5" → "Claude Opus 5.5")
                            text: card.modelData.kind === "openrouter" && modelData.caps.label ? modelData.caps.label.split(": ").pop() : modelData.name
                            color: Ui.text; font.pixelSize: Ui.fontBody; elide: Text.ElideRight
                            ToolTip.visible: nameHover.hovered && text !== modelData.name
                            ToolTip.text: modelData.name
                            HoverHandler { id: nameHover }
                        }
                        Chip { visible: modelData.caps.tools !== undefined; text: modelData.caps.tools ? qsTr("tools") : qsTr("no tools"); tint: modelData.caps.tools ? Ui.ok : Ui.warn }
                        Chip { visible: modelData.caps.vision !== undefined; text: modelData.caps.vision ? qsTr("vision") : qsTr("no vision"); tint: modelData.caps.vision ? Ui.ok : Ui.muted }
                        Chip { visible: modelData.caps.reasoning === true; text: qsTr("reasoning"); tint: Ui.ok }
                        Chip { // context size: what agents work within before compacting
                            readonly property int ctx: modelData.caps.context_user || modelData.caps.context || 0
                            text: ctx ? qsTr("%1 ctx").arg(ctx >= 1e6 ? (ctx / 1e6).toLocaleString(Qt.locale(), 'f', 1) + "M" : Math.round(ctx / 1000) + "k") : qsTr("ctx ?")
                            tint: ctx ? Ui.muted : Ui.warn
                            clickable: true
                            onClicked: dlg.editPrices(modelData)
                        }
                        IconButton {
                            icon: "tag"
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
        visible: dlg.tab === 0 && dlg.kind !== "openrouter"
        Layout.fillWidth: true
        spacing: 8
        Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: dlg.kindInfo.hint; color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap }
        PrimaryButton {
            visible: dlg.kindInfo.url !== ""
            quiet: true
            text: qsTr("Get a key")
            trailingIcon: "external-link"
            onClicked: backend.openLink(dlg.kindInfo.url)
        }
    }
    RowLayout {
        visible: dlg.tab === 0 && dlg.kind !== "openrouter"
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
        visible: dlg.tab === 0 && dlg.kind !== "openrouter"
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
    OpenRouterConnect {
        objectName: "openRouterConnect"
        visible: dlg.tab === 0 && dlg.kind === "openrouter"
        Layout.fillWidth: true
        Layout.topMargin: 4
        onChooseModels: (id) => orModels.show(id)
    }
    OpenRouterModels { id: orModels; objectName: "orModels" }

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

    // ===== Server =====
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
                Text {
                    textFormat: Text.PlainText
                    visible: !!backend.server.version
                    text: qsTr("Server %1 · this app %2").arg(backend.server.version || "").arg(backend.appVersion)
                    color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono
                }
            }
            ConfirmButton { text: qsTr("Change server"); confirmText: qsTr("Change server?"); onConfirmed: backend.chooseServer() }
        }
    }
    // the server and this app are different versions: what to do about it
    Rectangle {
        visible: dlg.tab === 3 && backend.serverUpdate !== ""
        Layout.fillWidth: true
        implicitHeight: upd.implicitHeight + 24
        radius: Math.max(Ui.radius, 10)
        color: Ui.accentSoft
        border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.5)
        RowLayout {
            id: upd
            x: 14; y: 12
            width: parent.width - 28
            spacing: 12
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: Ui.strong; font.pixelSize: Ui.fontBody
                text: backend.updating !== "" ? backend.updating : ({
                    "update": qsTr("The server runs an older version. Update it to this app's: chats keep running, and machines follow on their own."),
                    "restart": qsTr("A newer version is installed on this computer. Restart the server to use it: chats keep running."),
                    "package": qsTr("The server runs an older version, installed there by a package: update the package on the server."),
                    "app-older": qsTr("This app is older than the server. Update it: make install in the Switchboard checkout.")
                })[backend.serverUpdate] || ""
            }
            PrimaryButton {
                visible: backend.serverUpdate === "update" || backend.serverUpdate === "restart"
                text: backend.serverUpdate === "update" ? qsTr("Update server") : qsTr("Restart server")
                busy: backend.updating !== ""
                enabled: backend.updating === ""
                onClicked: {
                    dlg.err = ""
                    const done = (e) => dlg.err = e || ""
                    if (backend.serverUpdate === "update") backend.updateServer(done)
                    else backend.restartServer(done)
                }
            }
        }
    }
    Text {
        visible: dlg.tab === 3
        Layout.fillWidth: true
        text: backend.remoteServer
            ? qsTr("Everything (projects, chats, memory, settings) lives on the server, so every app connected to it shows the same and you continue where you left off. To connect another computer or a phone, enter this server's address in its Switchboard app.")
            : qsTr("Everything (projects, chats, memory, settings) lives on this computer. Change server to move to one on your network.")
        textFormat: Text.PlainText
        color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
    }

    // ===== Machines =====
    MachinesPane {
        id: machinesPane
        // the setup's progress comes into view as it starts
        onSettingUpChanged: if (settingUp) Qt.callLater(dlg.scrollToEnd)
        visible: dlg.tab === 4
        Layout.fillWidth: true
    }

    // ===== Chat =====
    Rectangle {
        visible: dlg.tab === 5
        Layout.fillWidth: true
        implicitHeight: dbg.implicitHeight + 24
        radius: Math.max(Ui.radius, 10)
        color: Ui.surface
        border.color: Ui.line
        RowLayout {
            id: dbg
            x: 14; y: 12
            width: parent.width - 28
            spacing: 12
            Column {
                Layout.fillWidth: true
                spacing: 3
                Text { textFormat: Text.PlainText; text: qsTr("Show every tool call and thought"); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                Text {
                    width: parent.width
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: qsTr("For debugging agents. Off, a chat shows what the agent is doing as one live line per run of steps, then a short summary; helpers appear as cards with their progress.")
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall + 1
                }
            }
            Switch {
                checked: backend.showDetails
                onToggled: backend.showDetails = checked
            }
        }
    }
    Rectangle {
        visible: dlg.tab === 5
        Layout.fillWidth: true
        implicitHeight: ret.implicitHeight + 24
        radius: Math.max(Ui.radius, 10)
        color: Ui.surface
        border.color: Ui.line
        ColumnLayout {
            id: ret
            x: 14; y: 12
            width: parent.width - 28
            spacing: 10
            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                Column {
                    Layout.fillWidth: true
                    spacing: 3
                    Text { textFormat: Text.PlainText; text: qsTr("Delete archived chats after"); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                    Text {
                        width: parent.width
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        text: qsTr("A chat left in the archive this long goes with its helpers: transcript, branch, workspace and the attachments only it used. What was pushed or opened as a pull request on GitHub or GitLab stays, and so do project memory and artifacts other chats made. A chat holding unsaved work, or work that isn't in the project base or upstream yet, is never deleted.")
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall + 1
                    }
                }
                Select {
                    id: retSel
                    Layout.preferredWidth: 140
                    Layout.alignment: Qt.AlignTop
                    model: [qsTr("Never"), qsTr("7 days"), qsTr("14 days"), qsTr("30 days"), qsTr("90 days"), qsTr("Custom…")]
                    onActivated: (i) => {
                        if (i < dlg.retentionDays.length) dlg.saveRetention(dlg.retentionDays[i])
                        else retCustom.forceActiveFocus() // saved with Enter or Set
                    }
                }
            }
            RowLayout { // a number of days of one's own
                visible: retSel.currentIndex === dlg.retentionDays.length
                Layout.alignment: Qt.AlignRight
                spacing: 8
                Field {
                    id: retCustom
                    Layout.preferredWidth: 80
                    horizontalAlignment: TextInput.AlignRight
                    placeholderText: qsTr("days")
                    validator: IntValidator { bottom: 1; top: 365 }
                    onAccepted: retSet.clicked()
                }
                Text { textFormat: Text.PlainText; text: qsTr("days (1 to 365)"); color: Ui.muted; font.pixelSize: Ui.fontSmall + 1 }
                PrimaryButton {
                    id: retSet
                    text: qsTr("Set")
                    quiet: true
                    enabled: retCustom.acceptableInput && parseInt(retCustom.text) !== dlg.retention
                    onClicked: if (enabled) dlg.saveRetention(parseInt(retCustom.text))
                }
            }
        }
    }

    // ===== Backups =====
    BackupsPane {
        visible: dlg.tab === 6
        Layout.fillWidth: true
    }

    // ===== Web search =====
    WebSearchPane {
        id: webSearchPane
        visible: dlg.tab === 7
        Layout.fillWidth: true
    }

    // ===== Git connections =====
    GitConnections {
        visible: dlg.tab === 1
        Layout.fillWidth: true
    }
    McpConnections { // connected tools (remote MCP servers)
        visible: dlg.tab === 1
        Layout.fillWidth: true
    }
    RepoPolicy { // what repository addresses may name
        id: repoPolicy
        visible: dlg.tab === 1
        Layout.fillWidth: true
    }

    Text { textFormat: Text.PlainText; visible: dlg.err !== ""; text: dlg.err; color: Ui.bad; font.pixelSize: Ui.fontSmall; Layout.fillWidth: true; wrapMode: Text.Wrap }

    footer: [ Item { Layout.fillWidth: true }, PrimaryButton { text: qsTr("Done"); quiet: true; onClicked: dlg.close() } ]
}
