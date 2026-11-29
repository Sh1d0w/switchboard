import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Settings → Models: the model providers (your own servers and vendors' APIs) with their
// models, memory search's embedding model, and adding a provider. Keys stay on the
// Switchboard machine: agent containers reach models only through Switchboard, which adds
// the key.
ColumnLayout {
    id: pane
    spacing: 28
    property bool active: false     // the page is open (memory search follows its embedding then)
    property string testing: ""
    property string err: ""
    property bool busy: false
    property string kind: "openai-compatible" // the provider being added
    readonly property var kinds: [
        { id: "openai-compatible", name: qsTr("Self-hosted"), icon: "server", hint: qsTr("Any server with an OpenAI-compatible API, such as one on your own hardware. The key is optional."), url: "" },
        { id: "anthropic", name: qsTr("Anthropic"), icon: "sparkles", hint: qsTr("Claude models, with an API key from the Claude Console."), url: "https://platform.claude.com/settings/keys" },
        { id: "openai", name: qsTr("OpenAI"), icon: "bot", hint: qsTr("GPT and o-series models, with an API key from the OpenAI platform."), url: "https://platform.openai.com/api-keys" },
        { id: "google", name: qsTr("Google"), icon: "shapes", hint: qsTr("Gemini models, with an API key from Google AI Studio."), url: "https://aistudio.google.com/apikey" },
        { id: "openrouter", name: qsTr("OpenRouter"), icon: "route", hint: "", url: "" } // its own guided setup (OpenRouterConnect)
    ]
    readonly property var kindInfo: kinds.find(k => k.id === kind)
    function kindOf(id) { return kinds.find(k => k.id === id) || kinds[0] }
    property string priceFor: ""   // the model whose prices are being edited
    readonly property var priceModel: priceFor ? (backend.models.find(m => m.id === priceFor) || null) : null
    property var prices: ({})
    function editPrices(m) {
        if (priceFor === m.id) { priceFor = ""; return }
        prices = { in: m.caps.price_in ? String(m.caps.price_in) : "", out: m.caps.price_out ? String(m.caps.price_out) : "",
                   cached: m.caps.price_cached ? String(m.caps.price_cached) : "", ctx: m.caps.context_user ? String(m.caps.context_user) : "" }
        priceFor = m.id
    }
    function ctxText(n) { return n >= 1e6 ? (n / 1e6).toLocaleString(Qt.locale(), 'f', 1) + "M" : Math.round(n / 1000) + "k" }

    property var memSearch: ({})
    property bool memBusy: false
    function loadMemSearch() { backend.request("GET", "/memory-search", null, (e, r) => pane.memSearch = e ? {} : r) }
    // the server's default advisor model ("": none); loaded with the page
    property string advisor: ""
    property bool advisorBusy: false
    function loadAdvisor() { backend.request("GET", "/settings/advisor", null, (e, r) => { if (!e && r) pane.advisor = r.model || "" }) }
    Connections { target: backend; function onAdvisorChanged(model) { pane.advisor = model } }
    Timer { // follow the background embedding while it runs
        interval: 3000
        repeat: true
        running: pane.active && !!pane.memSearch.embedding_model && (pane.memSearch.embedded || 0) < (pane.memSearch.chunks || 0)
        onTriggered: pane.loadMemSearch()
    }

    // ===== the providers =====
    SettingsSection {
        title: qsTr("Providers")
        description: qsTr("Keys stay on the server: agents reach models only through Switchboard, which adds the key.")

        EmptyState {
            visible: backend.providers.length === 0
            Layout.topMargin: 8
            Layout.bottomMargin: 8
            icon: "bot"
            title: qsTr("No providers yet")
            text: qsTr("Add your own model server or a vendor's API below, and its models show up here.")
        }

        Repeater {
            model: backend.providers
            delegate: SettingsCard {
                id: card
                required property var modelData
                readonly property var info: pane.kindOf(modelData.kind)
                readonly property var models: backend.models.filter(m => m.provider_id === card.modelData.id)
                padding: 0
                spacing: 0

                SettingsListRow { // the provider
                    title: card.modelData.name
                    subtitle: card.modelData.kind === "openai-compatible" ? card.modelData.base_url : qsTr("%1 API").arg(card.info.name)
                    mono: card.modelData.kind === "openai-compatible"
                    leadingWidth: 34
                    leading: IconTile { icon: card.info.icon }
                    badges: [
                        Chip {
                            icon: card.modelData.has_key ? "key-round" : ""
                            text: card.modelData.has_key ? qsTr("key set") : qsTr("no key")
                            tint: card.modelData.has_key ? Ui.ok : Ui.muted
                        }
                    ]
                    actionsWidth: card.modelData.kind === "openrouter" ? 196 : 64
                    actions: [
                        PrimaryButton { // OpenRouter: the models are picked from its catalog
                            visible: card.modelData.kind === "openrouter"
                            text: qsTr("Choose models")
                            icon: "list-checks"
                            quiet: true
                            implicitHeight: 28
                            onClicked: orModels.show(card.modelData.id)
                        },
                        IconButton { icon: "refresh-cw"; tip: qsTr("Refresh models"); onClicked: backend.request("POST", "/providers/" + card.modelData.id + "/refresh", null, () => backend.refresh()) },
                        IconButton { icon: "trash-2"; tip: qsTr("Remove"); hoverTint: Ui.bad; onClicked: backend.request("DELETE", "/providers/" + card.modelData.id, null, () => backend.refresh()) }
                    ]
                }

                Repeater { // its models
                    model: card.models
                    delegate: SettingsListRow {
                        id: mrow
                        required property var modelData
                        readonly property int ctx: modelData.caps.context_user || modelData.caps.context || 0
                        divider: true
                        titleWeight: Font.Medium
                        // OpenRouter's ids say less than its names ("Anthropic: Claude Opus 5.5" → "Claude Opus 5.5")
                        title: card.modelData.kind === "openrouter" && modelData.caps.label ? modelData.caps.label.split(": ").pop() : modelData.name
                        subtitle: title !== modelData.name ? modelData.name : ""
                        mono: true
                        leadingWidth: 34
                        leading: Item {
                            width: 34; height: 16
                            Rectangle { // tested: a light like the provider's
                                anchors.centerIn: parent
                                width: 6; height: 6; radius: 3
                                color: mrow.modelData.tested ? Ui.ok : Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.6)
                            }
                        }
                        metaWidth: 272
                        meta: [
                            Item { Layout.fillWidth: true },
                            Chip { visible: mrow.modelData.caps.tools !== undefined; text: mrow.modelData.caps.tools ? qsTr("tools") : qsTr("no tools"); tint: mrow.modelData.caps.tools ? Ui.ok : Ui.warn },
                            Chip { visible: mrow.modelData.caps.vision !== undefined; text: mrow.modelData.caps.vision ? qsTr("vision") : qsTr("no vision"); tint: mrow.modelData.caps.vision ? Ui.ok : Ui.muted },
                            Chip { visible: mrow.modelData.caps.reasoning === true; text: qsTr("reasoning"); tint: Ui.ok },
                            Chip { // context size: what agents work within before compacting
                                text: mrow.ctx ? qsTr("%1 ctx").arg(pane.ctxText(mrow.ctx)) : qsTr("ctx ?")
                                tint: mrow.ctx ? Ui.muted : Ui.warn
                                clickable: true
                                tip: qsTr("Context size: set it with the prices")
                                onClicked: pane.editPrices(mrow.modelData)
                            }
                        ]
                        actionsWidth: 116
                        actions: [
                            IconButton {
                                icon: "tag"
                                active: pane.priceFor === mrow.modelData.id || (mrow.modelData.caps.price_in || 0) + (mrow.modelData.caps.price_out || 0) > 0
                                tip: (mrow.modelData.caps.price_in || mrow.modelData.caps.price_out)
                                     ? qsTr("Prices: $%1 in / $%2 out per million tokens").arg(mrow.modelData.caps.price_in || 0).arg(mrow.modelData.caps.price_out || 0)
                                     : qsTr("Set prices, for the cost in Usage")
                                onClicked: pane.editPrices(mrow.modelData)
                            },
                            PrimaryButton {
                                Layout.leftMargin: 6
                                Layout.preferredWidth: 78
                                text: mrow.modelData.tested ? qsTr("Re-test") : qsTr("Test")
                                quiet: true
                                implicitHeight: 28
                                busy: pane.testing === mrow.modelData.id
                                onClicked: {
                                    pane.testing = mrow.modelData.id
                                    backend.request("POST", "/models/test", { id: mrow.modelData.id }, (e) => { pane.testing = ""; pane.err = e || ""; backend.refresh() })
                                }
                            }
                        ]

                        Loader { // its prices and context size, open in place (made only when opened)
                            active: pane.priceFor === mrow.modelData.id
                            Layout.fillWidth: true
                            sourceComponent: Component {
                        Rectangle {
                            implicitHeight: priceGrid.implicitHeight + 24
                            radius: Math.max(Ui.smallRadius, 8)
                            color: Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.35)
                            border.color: Ui.line
                            GridLayout {
                                id: priceGrid
                                x: 12; y: 12
                                width: parent.width - 24
                                columns: 5
                                columnSpacing: 10
                                rowSpacing: 4
                                FieldLabel { text: qsTr("Context (tokens)"); topPadding: 0 }
                                FieldLabel { text: qsTr("Input $/M"); topPadding: 0 }
                                FieldLabel { text: qsTr("Cached $/M"); topPadding: 0 }
                                FieldLabel { text: qsTr("Output $/M"); topPadding: 0 }
                                Item { implicitWidth: 1 }
                                Field {
                                    Layout.fillWidth: true
                                    placeholderText: pane.priceModel && pane.priceModel.caps.context ? String(pane.priceModel.caps.context) : qsTr("as reported")
                                    text: pane.prices.ctx || ""
                                    onTextEdited: pane.prices.ctx = text
                                    validator: RegularExpressionValidator { regularExpression: /^\d{0,8}$/ }
                                    ToolTip.visible: hovered
                                    ToolTip.text: qsTr("Context size in tokens; empty uses what the endpoint reports. Agents summarise the conversation before reaching it.")
                                }
                                Repeater {
                                    model: ["in", "cached", "out"]
                                    Field {
                                        required property string modelData
                                        Layout.fillWidth: true
                                        placeholderText: "0.00"
                                        text: pane.prices[modelData] || ""
                                        onTextEdited: pane.prices[modelData] = text
                                        validator: RegularExpressionValidator { regularExpression: /^\d{0,5}([.,]\d{0,4})?$/ }
                                    }
                                }
                                RowLayout {
                                    spacing: 4
                                    PrimaryButton {
                                        text: qsTr("Save")
                                        onClicked: {
                                            const n = (v) => Number(String(v || "0").replace(",", ".")) || 0
                                            backend.request("PATCH", "/models/" + pane.priceFor, { price_in: n(pane.prices.in), price_out: n(pane.prices.out), price_cached: n(pane.prices.cached),
                                                                                                  context: Math.round(n(pane.prices.ctx)) },
                                                            (e) => { pane.err = e || ""; if (!e) { pane.priceFor = ""; backend.refresh() } })
                                        }
                                    }
                                    IconButton { icon: "x"; tip: qsTr("Cancel"); onClicked: pane.priceFor = "" }
                                }
                            }
                        }
                            }
                        }
                    }
                }
                Text { // a provider with no models yet
                    visible: card.models.length === 0
                    Layout.fillWidth: true
                    Layout.leftMargin: 64
                    Layout.bottomMargin: 14
                    textFormat: Text.PlainText
                    text: card.modelData.kind === "openrouter" ? qsTr("No models chosen yet.") : qsTr("No models found yet: refresh once the server is up.")
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall + 1
                }
            }
        }
    }

    // ===== the advisor =====
    SettingsSection {
        title: qsTr("Advisor")
        SettingsCard {
            padding: 0
            spacing: 0
            SettingRow {
                title: qsTr("Second opinions")
                description: qsTr("A model helpers and plain chats consult on their plan, when stuck, or when you ask. Projects can choose their own or turn it off.")
                hint: qsTr("The coordinator never consults it: it only delegates. Each consultation shows in the chat as a card and counts in Usage under its model. Pick a stronger model than the ones doing the work.")
                controlWidth: 300
                Select {
                    id: advisorModel
                    objectName: "advisorDefault"
                    Layout.preferredWidth: 220
                    readonly property var ids: [""].concat(backend.models.map(m => m.id))
                    model: [qsTr("None")].concat(backend.models.map(m => backend.modelLabel(m.id)))
                    // shows what's saved: when it loads or changes, and when the list of models
                    // changes (a new list starts at 0, "None", which Use would then save)
                    function sync() { currentIndex = Math.max(0, ids.indexOf(pane.advisor)) }
                    Component.onCompleted: sync()
                    onModelChanged: sync() // (after the list reset the index)
                    Connections { target: pane; function onAdvisorChanged() { advisorModel.sync() } }
                }
                PrimaryButton {
                    text: qsTr("Use")
                    quiet: true
                    busy: pane.advisorBusy
                    enabled: advisorModel.ids[advisorModel.currentIndex] !== pane.advisor
                    onClicked: {
                        pane.advisorBusy = true
                        backend.request("PUT", "/settings/advisor", { model: advisorModel.ids[advisorModel.currentIndex] }, (e, r) => {
                            pane.advisorBusy = false
                            pane.err = e || ""
                            if (!e) {
                                pane.advisor = r.model || ""
                                advisorModel.sync()
                                backend.toast(pane.advisor ? qsTr("Chats now consult %1").arg(backend.modelLabel(pane.advisor))
                                                           : qsTr("No default advisor"))
                            }
                        })
                    }
                }
            }
        }
    }

    // ===== memory search =====
    SettingsSection {
        title: qsTr("Memory search")
        SettingsCard {
            padding: 0
            spacing: 0
            SettingRow {
                title: qsTr("Search by meaning")
                description: qsTr("Agents always search project memory by keywords. An embedding model also finds passages by meaning.")
                hint: qsTr("Any provider that serves embeddings works. Switchboard tests the model before saving it; switching models embeds memory again in the background.")
                controlWidth: 300
                Select {
                    id: embModel
                    Layout.preferredWidth: 220
                    readonly property var ids: [""].concat(backend.models.map(m => m.id))
                    model: [qsTr("Keywords only")].concat(backend.models.map(m => backend.modelLabel(m.id)))
                    // (as the advisor's: kept in step with what's saved, not reset by a new list)
                    function sync() { currentIndex = Math.max(0, ids.indexOf(pane.memSearch.embedding_model || "")) }
                    Component.onCompleted: sync()
                    onModelChanged: sync() // (after the list reset the index)
                    Connections { target: pane; function onMemSearchChanged() { embModel.sync() } }
                }
                PrimaryButton {
                    text: qsTr("Use")
                    quiet: true
                    busy: pane.memBusy
                    enabled: embModel.ids[embModel.currentIndex] !== (pane.memSearch.embedding_model || "")
                    onClicked: {
                        pane.memBusy = true
                        backend.request("PUT", "/memory-search", { embedding_model: embModel.ids[embModel.currentIndex] }, (e) => {
                            pane.memBusy = false
                            pane.err = e || ""
                            pane.loadMemSearch()
                        })
                    }
                }
                below: [
                    RowLayout { // how far the embedding has got
                        visible: !!pane.memSearch.embedding_model
                        Layout.fillWidth: true
                        spacing: 10
                        readonly property real done: (pane.memSearch.chunks || 0) > 0 ? (pane.memSearch.embedded || 0) / pane.memSearch.chunks : 1
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.maximumWidth: 220
                            implicitHeight: 4; radius: 2
                            color: Ui.line
                            Rectangle {
                                width: parent.width * parent.parent.done; height: parent.height; radius: 2
                                color: parent.parent.done >= 1 ? Ui.ok : Ui.accent
                                Behavior on width { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } }
                            }
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: qsTr("%1 of %2 memory passages embedded").arg(pane.memSearch.embedded || 0).arg(pane.memSearch.chunks || 0)
                            color: Ui.muted; font.pixelSize: Ui.fontSmall
                        }
                    }
                ]
            }
        }
    }

    // ===== adding a provider =====
    SettingsSection {
        title: qsTr("Add a provider")
        SettingsCard {
            spacing: 14
            Segmented { // what kind
                Layout.fillWidth: true
                options: pane.kinds.map(k => ({ key: k.id, label: k.name }))
                current: pane.kind
                onPicked: (k) => {
                    pane.kind = k
                    if (!pname.text || pane.kinds.some(x => x.name === pname.text)) pname.text = k === "openai-compatible" ? "" : pane.kindOf(k).name
                }
            }
            RowLayout {
                visible: pane.kind !== "openrouter"
                Layout.fillWidth: true
                spacing: 8
                Icon { name: pane.kindInfo.icon; size: 14; color: Ui.muted; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
                Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: pane.kindInfo.hint; color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap }
                PrimaryButton {
                    visible: pane.kindInfo.url !== ""
                    quiet: true
                    flat: true
                    implicitHeight: 28
                    text: qsTr("Get a key")
                    trailingIcon: "external-link"
                    onClicked: backend.openLink(pane.kindInfo.url)
                }
            }
            GridLayout {
                visible: pane.kind !== "openrouter"
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 10
                rowSpacing: 10
                Field { id: pname; Layout.preferredWidth: 180; placeholderText: qsTr("Name") }
                Field { id: purl; visible: pane.kind === "openai-compatible"; Layout.fillWidth: true; placeholderText: qsTr("Address, e.g. http://host:port/v1") }
                Field {
                    id: pkey
                    visible: pane.kind !== "openai-compatible"
                    Layout.fillWidth: true
                    placeholderText: qsTr("API key")
                    echoMode: TextInput.Password
                }
                Field {
                    id: pkeyOpt
                    visible: pane.kind === "openai-compatible"
                    Layout.columnSpan: 2
                    Layout.fillWidth: true
                    placeholderText: qsTr("API key (optional)")
                    echoMode: TextInput.Password
                }
            }
            RowLayout {
                visible: pane.kind !== "openrouter"
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                PrimaryButton {
                    text: qsTr("Add provider")
                    icon: "plus"
                    busy: pane.busy
                    enabled: pname.text.trim() !== "" && (pane.kind === "openai-compatible" ? /^https?:\/\//.test(purl.text.trim()) : pkey.text.trim() !== "")
                    onClicked: {
                        pane.busy = true
                        const compat = pane.kind === "openai-compatible"
                        backend.request("POST", "/providers", { name: pname.text.trim(), kind: pane.kind, base_url: compat ? purl.text.trim() : "",
                                                                api_key: (compat ? pkeyOpt.text : pkey.text).trim() }, (e, r) => {
                            pane.busy = false
                            pane.err = e || (r && r.warning) || ""
                            if (!e) { pname.text = ""; purl.text = ""; pkey.text = ""; pkeyOpt.text = ""; backend.refresh() }
                        })
                    }
                }
            }
            OpenRouterConnect {
                objectName: "openRouterConnect"
                visible: pane.kind === "openrouter"
                Layout.fillWidth: true
                onChooseModels: (id) => orModels.show(id)
            }
        }
    }

    ErrorBanner { text: pane.err; onDismissed: pane.err = "" }
    OpenRouterModels { id: orModels; objectName: "orModels" }
}
