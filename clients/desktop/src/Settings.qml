import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Settings: model providers, Git connections (GitHub App, GitLab token) and usage.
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
        { id: "openai-compatible", name: qsTr("Self-hosted"), hint: qsTr("Any OpenAI-compatible server: vLLM, llama.cpp, Ollama, LM Studio, your RTX 5090 box. The key is optional."), url: "" },
        { id: "anthropic", name: qsTr("Anthropic"), hint: qsTr("Claude models with an API key from the Claude Console (your plan's API credits apply)."), url: "https://platform.claude.com/settings/keys" },
        { id: "openai", name: qsTr("OpenAI"), hint: qsTr("GPT and o-series models with an API key from the OpenAI platform."), url: "https://platform.openai.com/api-keys" },
        { id: "google", name: qsTr("Google"), hint: qsTr("Gemini models with an API key from Google AI Studio."), url: "https://aistudio.google.com/apikey" }
    ]
    readonly property var kindInfo: kinds.find(k => k.id === kind)
    function openTab(i) { tab = i; err = ""; backend.loadConnections(); if (i === 2) loadUsage(); open() }
    function loadUsage() {
        backend.request("GET", "/usage?days=" + usageDays, null, (e, r) => { dlg.usage = e ? [] : r; if (e) dlg.err = e })
    }
    function tokens(n) { return n >= 1e6 ? (n / 1e6).toLocaleString(Qt.locale(), 'f', 1) + "M" : n >= 1e3 ? Math.round(n / 1e3) + "k" : String(n) }
    width: Math.min(680, (parent ? parent.width : 800) - 60)

    // tabs
    Row {
        spacing: 4
        Layout.bottomMargin: 6
        Repeater {
            model: [qsTr("Models"), qsTr("Git connections"), qsTr("Usage")]
            delegate: Rectangle {
                required property int index
                required property string modelData
                width: tl.implicitWidth + 28; height: 32
                radius: 16
                color: dlg.tab === index ? Ui.accentSoft : tHover.hovered ? Ui.selection : "transparent"
                border.color: dlg.tab === index ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.5) : Ui.line
                Behavior on color { ColorAnimation { duration: Ui.fast } }
                Text { id: tl; anchors.centerIn: parent; text: modelData; color: dlg.tab === index ? Ui.accent : Ui.text; font.pixelSize: Ui.fontBody }
                HoverHandler { id: tHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: { dlg.tab = index; dlg.err = ""; if (index === 2) dlg.loadUsage() } }
            }
        }
    }

    // ===== Models =====
    Text {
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
                    Text { text: card.modelData.name; color: Ui.strong; font.pixelSize: Ui.fontBody + 1; font.weight: Font.DemiBold }
                    Chip { text: (dlg.kinds.find(k => k.id === card.modelData.kind) || dlg.kinds[0]).name }
                    Text { Layout.fillWidth: true; text: card.modelData.base_url; color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono; elide: Text.ElideMiddle }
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
                        Text { Layout.fillWidth: true; text: modelData.name; color: Ui.text; font.pixelSize: Ui.fontBody; elide: Text.ElideRight }
                        Chip { visible: modelData.caps.tools !== undefined; text: modelData.caps.tools ? qsTr("tools ✓") : qsTr("tools ✕"); tint: modelData.caps.tools ? Ui.ok : Ui.warn }
                        Chip { visible: modelData.caps.vision !== undefined; text: modelData.caps.vision ? qsTr("vision ✓") : qsTr("vision ✕"); tint: modelData.caps.vision ? Ui.ok : Ui.muted }
                        Chip { visible: modelData.caps.reasoning === true; text: qsTr("reasoning") }
                        IconButton {
                            glyph: "$"
                            active: (modelData.caps.price_in || 0) + (modelData.caps.price_out || 0) > 0
                            tip: active ? qsTr("Prices: $%1 in / $%2 out per million tokens").arg(modelData.caps.price_in || 0).arg(modelData.caps.price_out || 0)
                                        : qsTr("Set prices, for the cost in Usage")
                            onClicked: priceRow.visible = !priceRow.visible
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
                    id: priceRow
                    visible: false
                    Layout.fillWidth: true
                    spacing: 8
                    Text { text: qsTr("USD per million tokens"); color: Ui.muted; font.pixelSize: Ui.fontSmall }
                    ComboBox {
                        id: priceModel
                        Layout.fillWidth: true
                        model: backend.models.filter(m => m.provider_id === card.modelData.id)
                        textRole: "name"
                        Material.roundedScale: theme.radius
                        onActivated: (i) => { pin.text = String(model[i].caps.price_in || ""); pout.text = String(model[i].caps.price_out || "") }
                    }
                    TextField { id: pin; Layout.preferredWidth: 80; placeholderText: qsTr("input"); inputMethodHints: Qt.ImhFormattedNumbersOnly; Material.roundedScale: theme.radius }
                    TextField { id: pout; Layout.preferredWidth: 80; placeholderText: qsTr("output"); inputMethodHints: Qt.ImhFormattedNumbersOnly; Material.roundedScale: theme.radius }
                    PrimaryButton {
                        text: qsTr("Save")
                        quiet: true
                        enabled: priceModel.currentIndex >= 0
                        onClicked: {
                            const m = priceModel.model[priceModel.currentIndex]
                            backend.request("PATCH", "/models/" + m.id, { price_in: Number(pin.text) || 0, price_out: Number(pout.text) || 0 },
                                            (e) => { dlg.err = e || ""; if (!e) { priceRow.visible = false; backend.refresh() } })
                        }
                    }
                }
            }
        }
    }
    FieldLabel { visible: dlg.tab === 0; text: qsTr("ADD A PROVIDER") }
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
                Text { anchors.centerIn: parent; text: modelData.name; color: on ? Ui.accent : Ui.text; font.pixelSize: Ui.fontBody; font.weight: on ? Font.DemiBold : Font.Normal }
                HoverHandler { id: kh; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: { dlg.kind = modelData.id; if (!pname.text || dlg.kinds.some(k => k.name === pname.text)) pname.text = modelData.id === "openai-compatible" ? "" : modelData.name } }
            }
        }
    }
    RowLayout {
        visible: dlg.tab === 0
        Layout.fillWidth: true
        spacing: 8
        Text { Layout.fillWidth: true; text: dlg.kindInfo.hint; color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap }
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
        TextField { id: pname; Layout.preferredWidth: 140; placeholderText: qsTr("Name"); Material.roundedScale: theme.radius }
        TextField { id: purl; visible: dlg.kind === "openai-compatible"; Layout.fillWidth: true; placeholderText: "http://rtx5090:8000/v1"; Material.roundedScale: theme.radius }
        TextField {
            id: pkey
            visible: dlg.kind !== "openai-compatible"
            Layout.fillWidth: true
            placeholderText: qsTr("API key")
            echoMode: TextInput.Password
            Material.roundedScale: theme.radius
        }
    }
    RowLayout {
        visible: dlg.tab === 0
        Layout.fillWidth: true
        spacing: 8
        TextField {
            id: pkeyOpt
            visible: dlg.kind === "openai-compatible"
            Layout.fillWidth: true
            placeholderText: qsTr("API key (optional)")
            echoMode: TextInput.Password
            Material.roundedScale: theme.radius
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
            Layout.fillWidth: true
            text: qsTr("Tokens agents used, per project and model. Costs show for models you gave prices ($ next to a model).")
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
                Layout.preferredWidth: 150
                text: (backend.projects.find(p => p.id === modelData.project_id) || { name: modelData.project_id }).name
                color: Ui.strong; font.pixelSize: Ui.fontBody; elide: Text.ElideRight
            }
            Text { Layout.fillWidth: true; text: (backend.models, backend.providers, backend.modelLabel(modelData.model_id)); color: Ui.text; font.pixelSize: Ui.fontSmall + 1; elide: Text.ElideRight }
            Text { text: qsTr("%1 in · %2 out").arg(dlg.tokens(modelData.input)).arg(dlg.tokens(modelData.output)); color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono }
            Text {
                Layout.preferredWidth: 70
                horizontalAlignment: Text.AlignRight
                text: modelData.cost > 0 ? "$" + modelData.cost.toLocaleString(Qt.locale(), 'f', 2) : "—"
                color: modelData.cost > 0 ? Ui.strong : Ui.muted; font.pixelSize: Ui.fontBody; font.family: Ui.mono
            }
        }
    }
    RowLayout {
        visible: dlg.tab === 2 && dlg.usage.length > 0
        Layout.fillWidth: true
        Item { Layout.fillWidth: true }
        Text {
            readonly property real total: dlg.usage.reduce((s, u) => s + u.cost, 0)
            text: qsTr("Total: %1").arg(total > 0 ? "$" + total.toLocaleString(Qt.locale(), 'f', 2) : qsTr("no priced usage"))
            color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
        }
    }
    Text {
        visible: dlg.tab === 2 && dlg.usage.length === 0
        Layout.fillWidth: true
        Layout.topMargin: 20
        horizontalAlignment: Text.AlignHCenter
        text: qsTr("No usage in this period yet.")
        color: Ui.muted; font.pixelSize: Ui.fontBody
    }

    // ===== Git connections =====
    GitConnections {
        visible: dlg.tab === 1
        Layout.fillWidth: true
    }

    Text { visible: dlg.err !== ""; text: dlg.err; color: Ui.bad; font.pixelSize: Ui.fontSmall; Layout.fillWidth: true; wrapMode: Text.Wrap }

    footer: [ Item { Layout.fillWidth: true }, PrimaryButton { text: qsTr("Done"); quiet: true; onClicked: dlg.close() } ]
}
