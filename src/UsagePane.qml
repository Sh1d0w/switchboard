import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Settings → Usage: tokens per project and model as the providers reported them for every
// request, over today, a week or a month. Costs use the prices a model had when it was used
// (set with the tag beside a model in Models).
ColumnLayout {
    id: pane
    spacing: 20
    property var usage: []
    property int days: 1 // (as the dashboard's Today card)
    property bool loaded: false
    property string err: ""
    signal showModels()
    function load() {
        backend.request("GET", "/usage?days=" + days, null, (e, r) => { pane.usage = e ? [] : r; pane.err = e || ""; pane.loaded = true })
    }
    function tokens(n) { return n >= 999500 ? (n / 1e6).toLocaleString(Qt.locale(), 'f', 1) + "M" : n >= 1e3 ? Math.round(n / 1e3) + "k" : String(n) }
    function money(v) { return v > 0 && v < 0.01 ? "<$0.01" : "$" + v.toLocaleString(Qt.locale(), 'f', 2) }
    function sum(key) { return usage.reduce((s, u) => s + (u[key] || 0), 0) }
    readonly property real total: usage.reduce((s, u) => s + u.cost, 0)
    // every token, cache reads and writes too (an older server sends no total)
    readonly property real allTokens: usage.reduce((s, u) => s + (typeof u.tokens === "number" ? u.tokens : (u.input || 0) + (u.cache_write || 0) + (u.cached || 0) + (u.output || 0)), 0)
    // the table's number columns
    readonly property int numW: 76
    readonly property int costW: 76

    RowLayout {
        Layout.fillWidth: true
        spacing: 12
        Segmented {
            Layout.preferredWidth: 260
            options: [{ key: "1", label: qsTr("Today") }, { key: "7", label: qsTr("7 days") }, { key: "30", label: qsTr("30 days") }]
            current: String(pane.days)
            onPicked: (k) => { pane.days = parseInt(k); pane.load() }
        }
        Item { Layout.fillWidth: true }
        Text {
            textFormat: Text.PlainText
            visible: pane.usage.length > 0
            text: qsTr("%1 tokens").arg(pane.tokens(pane.allTokens)) + "  ·  " + qsTr("%n request(s)", "", pane.sum("requests"))
            color: Ui.muted
            font.pixelSize: Ui.fontSmall + 1
        }
    }

    // ---- at a glance ----
    GridLayout {
        visible: pane.usage.length > 0
        Layout.fillWidth: true
        columns: pane.width > 560 ? 4 : 2
        columnSpacing: 10
        rowSpacing: 10
        Repeater {
            model: [
                { label: qsTr("Cost"), value: pane.total > 0 ? pane.money(pane.total) : "—", note: pane.total > 0 ? "" : qsTr("no prices set"), icon: "coins" },
                { label: qsTr("Input"), value: pane.tokens(pane.sum("input") + pane.sum("cache_write")), note: qsTr("tokens"), icon: "arrow-up" },
                { label: qsTr("Cached"), value: pane.tokens(pane.sum("cached")), note: qsTr("tokens read again"), icon: "layers" },
                { label: qsTr("Output"), value: pane.tokens(pane.sum("output")), note: qsTr("tokens"), icon: "arrow-down" }
            ]
            SettingsCard {
                required property var modelData
                Layout.preferredWidth: 1
                padding: 14
                spacing: 4
                RowLayout {
                    spacing: 6
                    Icon { name: modelData.icon; size: 13; color: Ui.muted }
                    Text { textFormat: Text.PlainText; text: modelData.label; color: Ui.muted; font.pixelSize: Ui.fontSmall + 1 }
                }
                Text { textFormat: Text.PlainText; text: modelData.value; color: Ui.strong; font.pixelSize: Ui.fontTitle + 3; font.weight: Font.DemiBold }
                Text { textFormat: Text.PlainText; text: modelData.note; color: Ui.muted; font.pixelSize: Ui.fontSmall; visible: text !== "" }
            }
        }
    }

    // ---- per project and model ----
    SettingsCard {
        visible: pane.usage.length > 0
        padding: 0
        spacing: 0
        SettingsListRow {
            header: true
            title: qsTr("Project and model")
            metaWidth: 3 * pane.numW + 12
            meta: [
                Text { textFormat: Text.PlainText; Layout.preferredWidth: pane.numW; horizontalAlignment: Text.AlignRight; text: qsTr("Input"); color: Ui.muted; font.pixelSize: Ui.fontSmall; font.weight: Font.Medium },
                Text { textFormat: Text.PlainText; Layout.preferredWidth: pane.numW; horizontalAlignment: Text.AlignRight; text: qsTr("Cached"); color: Ui.muted; font.pixelSize: Ui.fontSmall; font.weight: Font.Medium },
                Text { textFormat: Text.PlainText; Layout.preferredWidth: pane.numW; horizontalAlignment: Text.AlignRight; text: qsTr("Output"); color: Ui.muted; font.pixelSize: Ui.fontSmall; font.weight: Font.Medium }
            ]
            trailingWidth: pane.costW
            trailing: Text { textFormat: Text.PlainText; text: qsTr("Cost"); color: Ui.muted; font.pixelSize: Ui.fontSmall; font.weight: Font.Medium }
        }
        Repeater {
            model: pane.usage
            SettingsListRow {
                required property var modelData
                divider: true
                title: (backend.projects.find(p => p.id === modelData.project_id) || { name: modelData.project_id }).name
                subtitle: (backend.models, backend.providers, backend.modelLabel(modelData.model_id))
                metaWidth: 3 * pane.numW + 12
                meta: [
                    Text { textFormat: Text.PlainText; Layout.preferredWidth: pane.numW; horizontalAlignment: Text.AlignRight; text: pane.tokens(modelData.input + modelData.cache_write); color: Ui.text; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono },
                    Text { textFormat: Text.PlainText; Layout.preferredWidth: pane.numW; horizontalAlignment: Text.AlignRight; text: pane.tokens(modelData.cached); color: Ui.text; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono },
                    Text { textFormat: Text.PlainText; Layout.preferredWidth: pane.numW; horizontalAlignment: Text.AlignRight; text: pane.tokens(modelData.output); color: Ui.text; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono }
                ]
                trailingWidth: pane.costW
                trailing: Text {
                    textFormat: Text.PlainText
                    text: modelData.cost > 0 ? pane.money(modelData.cost) : "—"
                    color: modelData.cost > 0 ? Ui.strong : Ui.muted
                    font.pixelSize: Ui.fontBody
                    font.family: Ui.mono
                }
            }
        }
    }
    RowLayout { // where costs come from
        visible: pane.usage.length > 0
        Layout.fillWidth: true
        spacing: 6
        Icon { name: "info"; size: 13; color: Ui.muted }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: qsTr("Costs use the prices set on each model, as they were when it was used.")
            color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
        }
        PrimaryButton { quiet: true; flat: true; implicitHeight: 28; text: qsTr("Set prices"); icon: "tag"; onClicked: pane.showModels() }
    }

    SettingsCard {
        visible: pane.loaded && pane.usage.length === 0 && pane.err === ""
        padding: 32
        EmptyState {
            icon: "gauge"
            title: pane.days === 1 ? qsTr("No usage today") : qsTr("No usage in the last %1 days").arg(pane.days)
            text: qsTr("Tokens show up here as soon as agents use a model.")
            actionText: pane.days < 30 ? qsTr("Show the last 30 days") : ""
            onAction: { pane.days = 30; pane.load() }
        }
    }

    ErrorBanner { text: pane.err; onDismissed: pane.err = "" }
}
