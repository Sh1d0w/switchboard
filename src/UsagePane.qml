import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "usage.js" as Usage

// Settings → Usage: what the models used over a period, for every account and model or the
// picked ones, and what is known of the plans' limits. One unfiltered report feeds the whole
// page (usage.js filters it). An older server's page has the totals and splits only.
ColumnLayout {
    id: pane
    spacing: 16
    property int days: 1
    property var report: null
    property real arrived: 0        // when the report came, on this computer's clock
    property real now: Date.now()   // the server's clock, ms
    property var accounts: []       // the filters: account ids, models' short names
    property var models: []
    property string metric: "tokens"
    property bool loaded: false
    property string err: ""
    property int seq: 0
    signal showModels()

    readonly property bool overTime: backend.usageReportSupported
    readonly property var view: (backend.models, backend.providers, report
        ? Usage.view(report, { accounts: accounts, models: models }, modelName, isPlan, metric) : null)
    readonly property bool some: view !== null && report.rows.length > 0

    // a visit starts unfiltered
    function load() { accounts = []; models = []; fetch(false) }
    function fetch(quiet) {
        const old = !overTime
        if (old && days === 365) days = 30 // (picked on another server: this one has no year)
        const mine = ++seq, asked = days
        backend.request("GET", (old ? "/usage?days=" : "/usage/report?days=") + asked, null, (e, r) => {
            if (mine !== pane.seq) return // (a newer question is out)
            pane.loaded = true
            if (e) {
                if (quiet) return // (what's shown stays; the next minute asks again)
                pane.report = null
                pane.err = e
                return
            }
            pane.err = ""
            pane.arrived = Date.now()
            pane.report = old ? Usage.legacy(r, asked, pane.arrived) : r
            pane.tick()
        })
    }
    function tick() { if (report) now = report.now + Date.now() - arrived }
    Timer { interval: 60000; repeat: true; running: pane.visible && pane.loaded; onTriggered: pane.fetch(true) }
    Timer { interval: 15000; repeat: true; running: pane.visible && pane.report !== null; onTriggered: pane.tick() }

    // ---- names, colours, figures ----
    function modelName(id) { return backend.modelParts(id).name }
    function provider(id) { return backend.providers.find(p => p.id === id) }
    function isPlan(id) { const p = provider(id); return !!p && Ui.isSubscription(p.kind) }
    function accountName(id) { return (provider(id) || { name: qsTr("Removed account") }).name }
    function accountKind(id) { const p = provider(id); return !p ? "" : isPlan(id) ? qsTr("Subscription") : p.has_key ? qsTr("API key") : qsTr("No key") }
    function projectName(row) { return row.operator ? qsTr("Operator") : (backend.projects.find(p => p.id === row.id) || { name: qsTr("Removed project") }).name }
    // the theme's own colours, without those too close to one already in
    readonly property var tints: [Ui.accent, Ui.agent, Ui.link, Ui.ok, Ui.warn].reduce((all, c) =>
        all.some(o => Ui.alike(o, c)) ? all : all.concat([c]), [])
    function colorOf(account) { const i = view ? view.order.indexOf(account) : 0; return i >= 0 && i < tints.length ? tints[i] : Ui.muted }

    function count(n) { return Number(n).toLocaleString(Qt.locale(), 'f', 0) }
    function tokens(n) {
        return n >= 999.5e6 ? (n / 1e9).toLocaleString(Qt.locale(), 'f', 2) + "B" : n >= 999500 ? (n / 1e6).toLocaleString(Qt.locale(), 'f', 1) + "M"
             : n >= 1e3 ? Math.round(n / 1e3) + "k" : String(n)
    }
    function money(v) { return v > 0 && v < 0.01 ? "<$0.01" : "$" + v.toLocaleString(Qt.locale(), 'f', 2) }
    function costText(row) { return row.cost > 0 ? money(row.cost) : row.plan ? qsTr("Plan") : "—" }
    function figure(v) { return shownMetric === "cost" ? money(v) : shownMetric === "requests" ? count(v) : tokens(v) }
    readonly property bool priced: view !== null && view.total.cost > 0
    readonly property string shownMetric: view ? view.metric : metric

    // ---- words for the period ----
    readonly property int span: report ? report.days : days
    readonly property string lastDays: span === 365 ? qsTr("last 12 months") : qsTr("last %1 days").arg(span)
    function change() {
        if (!view || view.change === null) return ""
        const by = Math.round(Math.abs(view.change) * 100)
        const before = span === 1 ? qsTr("this time yesterday") : qsTr("the %1 days before").arg(span)
        return by < 1 ? qsTr("About the same as %1").arg(before) : by > 999 ? qsTr("Over 10 times %1").arg(before)
             : view.change > 0 ? qsTr("%1% more than %2").arg(by).arg(before) : qsTr("%1% less than %2").arg(by).arg(before)
    }
    function escaped(s) { return String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;") }
    function named(list, several) { return "<b>" + escaped(list.length <= 2 ? list.join(", ") : several.arg(list.length)) + "</b>" }
    readonly property string accountsText: named(accounts.map(accountName), qsTr("%1 accounts"))
    readonly property string modelsText: named(models, qsTr("%1 models"))
    function showing() {
        const what = accounts.length === 0 ? modelsText : models.length === 0 ? accountsText : qsTr("%1 on %2").arg(modelsText).arg(accountsText)
        const part = view.share > 0 && view.share < 0.01 ? "<1" : String(Math.round(view.share * 100))
        return span === 1 ? qsTr("Showing %1, %2% of all tokens today").arg(what).arg(part)
             : span === 365 ? qsTr("Showing %1, %2% of all tokens in these 12 months").arg(what).arg(part)
             : qsTr("Showing %1, %2% of all tokens in these %3 days").arg(what).arg(part).arg(span)
    }
    function stats() {
        if (!view) return []
        const v = view, all = []
        const requests = (n) => n === 1 ? qsTr("1 request") : qsTr("%1 requests").arg(count(n))
        const apart = span === 1 || !v.today || models.length === 1 // (the requests have a figure of their own)
        all.push({ label: span === 1 ? qsTr("Tokens today") : qsTr("Tokens, %1").arg(lastDays), value: tokens(v.total.tokens), note: change() || (apart ? "" : requests(v.total.requests)) })
        if (span === 1 || !v.today) all.push({ label: qsTr("Requests"), value: count(v.total.requests), note: span === 1 ? qsTr("today") : "" })
        else all.push({ label: qsTr("Today so far"), value: tokens(v.today.tokens), note: requests(v.today.requests) })
        all.push(v.total.cost > 0 ? { label: qsTr("API cost"), value: money(v.total.cost), note: span > 1 && v.today ? qsTr("%1 today").arg(money(v.today.cost)) : "" }
               : v.plan ? { label: qsTr("API cost"), value: qsTr("None"), note: qsTr("covered by the plan") } : { label: qsTr("API cost"), value: "—", note: qsTr("no prices set") })
        if (models.length !== 1) all.push({ label: qsTr("Top model"), value: v.top ? v.top.name : "—", note: v.top ? qsTr("%1% of tokens").arg(Math.round(v.top.share * 100)) : "" })
        else if (span === 1) all.push({ label: qsTr("Cached"), value: v.total.tokens > 0 ? Math.round(100 * v.total.cached / v.total.tokens) + "%" : "—", note: qsTr("of tokens") })
        else all.push({ label: qsTr("Requests"), value: count(v.total.requests), note: lastDays })
        return all
    }
    // (a bucket's local time on the server, "2026-12-17T00:00", read as is)
    function localDate(b) { const p = b.local.split(/[-T:]/).map(Number); return new Date(p[0], p[1] - 1, p[2], p[3], p[4]) }
    function bucketLabel(b) {
        const at = localDate(b), unit = report.bucket
        if (unit === "hour") return b.local.slice(11, 16)
        if (unit === "month") return at.toLocaleDateString(Qt.locale(), "MMM")
        return b.now ? qsTr("Today") : at.toLocaleDateString(Qt.locale(), span <= 7 ? "ddd d" : "d MMM")
    }
    function bucketTitle(b) {
        const at = localDate(b), unit = report.bucket
        return unit === "hour" ? b.local.slice(11, 16) : at.toLocaleDateString(Qt.locale(), unit === "month" ? "MMMM yyyy" : "ddd d MMM")
    }
    function flip(list, id) { return list.includes(id) ? list.filter(x => x !== id) : list.concat([id]) }
    function clearFilters() { accounts = []; models = [] }

    // ---- period and filters ----
    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Segmented {
            objectName: "usagePeriod"
            Layout.fillWidth: true
            Layout.maximumWidth: pane.overTime ? 316 : 240
            Layout.minimumWidth: 200
            options: [{ key: "1", label: qsTr("Today") }, { key: "7", label: qsTr("7 days") }, { key: "30", label: qsTr("30 days") }]
                .concat(pane.overTime ? [{ key: "365", label: qsTr("1 year") }] : [])
            current: String(pane.days)
            onPicked: (k) => { pane.days = parseInt(k); pane.fetch(false) }
        }
        Item { Layout.fillWidth: true }
        UsageFilter {
            objectName: "usageAccounts"
            visible: pane.some
            glyph: "key-round"
            all: qsTr("All accounts"); several: qsTr("%1 accounts")
            options: pane.some ? pane.view.order.concat(pane.accounts.filter(a => !pane.view.order.includes(a)))
                .map(id => ({ id: id, name: pane.accountName(id), note: pane.accountKind(id) })) : []
            picked: pane.accounts
            onFlipped: (id) => pane.accounts = pane.flip(pane.accounts, id)
            onCleared: pane.accounts = []
        }
        UsageFilter {
            objectName: "usageModels"
            visible: pane.some
            glyph: "bot"
            all: qsTr("All models"); several: qsTr("%1 models")
            options: {
                if (!pane.some) return []
                const names = Array.from(new Set(pane.report.rows.map(r => pane.modelName(r.model_id)).concat(pane.models)))
                return names.sort((a, b) => a.localeCompare(b)).map(n => ({ id: n, name: n }))
            }
            picked: pane.models
            onFlipped: (id) => pane.models = pane.flip(pane.models, id)
            onCleared: pane.models = []
        }
    }
    RowLayout {
        objectName: "usageShowing"
        visible: pane.some && pane.view.filtered
        Layout.fillWidth: true
        spacing: 8
        Icon { name: "list-filter"; size: 14; color: Ui.text }
        Text { Layout.fillWidth: true; textFormat: Text.StyledText; text: parent.visible ? pane.showing() : ""; wrapMode: Text.Wrap; color: Ui.text; font.pixelSize: Ui.fontBody }
        PrimaryButton { objectName: "usageClear"; quiet: true; flat: true; implicitHeight: 28; text: qsTr("Clear filters"); onClicked: pane.clearFilters() }
    }

    // ---- at a glance ----
    SettingsCard {
        visible: pane.some
        padding: 0
        RowLayout {
            Layout.fillWidth: true
            spacing: 0
            Repeater {
                model: pane.some ? pane.stats() : []
                Item {
                    id: stat
                    required property int index
                    required property var modelData
                    objectName: "usageStat"
                    Layout.fillWidth: true
                    Layout.preferredWidth: index === 0 ? 3 : 2
                    Layout.fillHeight: true
                    implicitHeight: cell.implicitHeight + 28
                    Rectangle { visible: stat.index > 0; y: 14; width: 1; height: parent.height - 28; color: Ui.line }
                    Column {
                        id: cell
                        x: 16; y: 14
                        width: parent.width - 24
                        spacing: 4
                        Text { width: parent.width; textFormat: Text.PlainText; text: stat.modelData.label; elide: Text.ElideRight; color: Ui.text; font.pixelSize: Ui.fontSmall }
                        Text {
                            width: parent.width; height: 30
                            textFormat: Text.PlainText; text: stat.modelData.value
                            color: Ui.strong; font.pixelSize: stat.index === 0 ? Ui.fontHead : Ui.fontTitle; font.weight: Font.DemiBold
                            fontSizeMode: Text.HorizontalFit; minimumPixelSize: Ui.fontBody; elide: Text.ElideRight
                            verticalAlignment: Text.AlignVCenter
                        }
                        Text { width: parent.width; textFormat: Text.PlainText; text: stat.modelData.note; wrapMode: Text.Wrap; color: Ui.text; font.pixelSize: Ui.fontSmall }
                    }
                }
            }
        }
    }

    // ---- Claude plans ----
    Repeater {
        model: pane.view ? pane.view.plans : []
        UsagePlanCard {
            required property var modelData
            objectName: "planCard"
            plan: modelData
            now: pane.now
            modelFilter: pane.models.length > 0
            tokens: pane.tokens
        }
    }

    UsageChatGptCard {
        objectName: "chatGptUsage"
        visible: !!pane.report && !!pane.report.chatgpt_plan && (pane.accounts.length === 0 || pane.accounts.includes(plan.provider_id))
        plan: pane.report && pane.report.chatgpt_plan || ({})
        now: pane.now
        period: pane.span === 1 ? qsTr("today") : pane.span === 365 ? qsTr("in the last 12 months") : qsTr("in the last %1 days").arg(pane.span)
        tokens: pane.tokens
        count: pane.count
        onSettings: pane.showModels()
    }

    // ---- over time ----
    SettingsCard {
        objectName: "usageChartCard"
        visible: pane.some && pane.report.buckets.length > 0
        spacing: 14
        RowLayout {
            Layout.fillWidth: true
            spacing: 14
            Text {
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: 4
                textFormat: Text.PlainText
                text: !pane.report || pane.report.bucket === "day" ? qsTr("Per day") : pane.report.bucket === "hour" ? qsTr("Per hour") : qsTr("Per month")
                color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
            }
            Flow {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: 5
                spacing: 12
                Repeater {
                    model: {
                        if (!pane.some) return []
                        const used = new Set([].concat(...pane.view.series.map(b => b.parts.map(p => p.account))))
                        const shown = pane.view.order.filter(a => used.has(a))
                        const one = pane.models.length === 1 && shown.length === 1 ? pane.models[0] : ""
                        const named = shown.filter(a => pane.view.order.indexOf(a) < pane.tints.length)
                        const keys = named.map(a => ({ color: pane.colorOf(a), name: one ? qsTr("%1 on %2").arg(one).arg(pane.accountName(a)) : pane.accountName(a) }))
                        if (shown.length > keys.length) keys.push({ color: Ui.muted, name: qsTr("Other accounts") })
                        if (pane.view.filtered) keys.push({ color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.4), name: qsTr("Everything else") })
                        return keys
                    }
                    Row {
                        required property var modelData
                        spacing: 5
                        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: height / 2; color: modelData.color }
                        Text { textFormat: Text.PlainText; text: modelData.name; color: Ui.text; font.pixelSize: Ui.fontSmall }
                    }
                }
            }
            Segmented {
                objectName: "usageMetric"
                Layout.alignment: Qt.AlignTop
                small: true
                cellMin: 76
                options: [{ key: "tokens", label: qsTr("Tokens") }].concat(pane.priced ? [{ key: "cost", label: qsTr("API cost") }] : []).concat([{ key: "requests", label: qsTr("Requests") }])
                current: pane.shownMetric
                onPicked: (k) => pane.metric = k
            }
        }
        UsageChart {
            objectName: "usageChart"
            Layout.fillWidth: true
            series: pane.view ? pane.view.series : []
            peak: pane.view ? pane.view.peak : 0
            ghost: pane.view !== null && pane.view.filtered
            labelOf: pane.bucketLabel
            titleOf: pane.bucketTitle
            valueOf: pane.figure
            colorOf: pane.colorOf
            nameOf: pane.accountName
        }
    }

    // ---- where it went ----
    RowLayout {
        visible: pane.some
        Layout.fillWidth: true
        spacing: 16
        UsageList {
            objectName: "usageByAccount"
            title: pane.models.length === 1 ? qsTr("Accounts using %1").arg(pane.models[0]) : qsTr("By account")
            rows: pane.view ? pane.view.accounts : []
            picking: pane.accounts.length > 0
            nameOf: (row) => pane.accountName(row.id)
            noteOf: (row) => pane.accountKind(row.id)
            tokens: pane.tokens
            colorOf: pane.colorOf
            onToggled: (id) => pane.accounts = pane.flip(pane.accounts, id)
        }
        UsageList {
            objectName: "usageByModel"
            title: pane.accounts.length === 1 ? qsTr("Models on %1").arg(pane.accountName(pane.accounts[0])) : qsTr("By model")
            rows: pane.view ? pane.view.models : []
            picking: pane.models.length > 0
            tokens: pane.tokens
            colorOf: pane.colorOf
            onToggled: (id) => pane.models = pane.flip(pane.models, id)
        }
    }
    UsageProjects {
        objectName: "usageByProject"
        visible: pane.some && rows.length > 0
        rows: pane.view ? pane.view.projects : []
        nameOf: pane.projectName
        accountName: pane.accountName
        tokens: pane.tokens
        costText: pane.costText
        colorOf: pane.colorOf
    }

    // ---- what the tokens were ----
    SettingsCard {
        id: kinds
        objectName: "usageKinds"
        visible: pane.some && !pane.view.filtered && pane.view.total.tokens > 0
        readonly property var parts: !pane.view ? [] : [
            { account: "cached", name: qsTr("Cached"), value: pane.view.total.cached },
            { account: "input", name: qsTr("Input"), value: pane.view.total.input },
            { account: "output", name: qsTr("Output"), value: pane.view.total.output }]
        function tint(kind) { return kind === "cached" ? Qt.rgba(Ui.text.r, Ui.text.g, Ui.text.b, 0.35) : kind === "input" ? Qt.rgba(Ui.text.r, Ui.text.g, Ui.text.b, 0.65) : Ui.strong }
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Text { textFormat: Text.PlainText; text: qsTr("What the tokens were"); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
            Text { Layout.fillWidth: true; horizontalAlignment: Text.AlignRight; textFormat: Text.PlainText; wrapMode: Text.Wrap; text: qsTr("Cached tokens are context read again, at a fraction of the input price"); color: Ui.text; font.pixelSize: Ui.fontSmall }
        }
        UsageBar { Layout.fillWidth: true; implicitHeight: 10; parts: kinds.parts.filter(p => p.value > 0); of: pane.view ? pane.view.total.tokens : 0; colorOf: kinds.tint }
        Row {
            spacing: 18
            Repeater {
                model: kinds.parts
                Row {
                    required property var modelData
                    spacing: 6
                    Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: height / 2; color: kinds.tint(modelData.account) }
                    Text { textFormat: Text.PlainText; text: modelData.name + " " + pane.tokens(modelData.value); color: Ui.text; font.pixelSize: Ui.fontSmall }
                }
            }
        }
    }
    RowLayout { // where costs come from
        visible: pane.some && !pane.view.filtered
        Layout.fillWidth: true
        spacing: 8
        Icon { name: "info"; size: 13; color: Ui.text }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: {
                const plans = pane.view ? pane.view.order.filter(pane.isPlan).map(pane.accountName) : []
                return qsTr("API cost uses the prices set on each model when it was used.")
                    + (plans.length === 1 ? " " + qsTr("%1 is covered by its plan.").arg(plans[0]) : plans.length > 1 ? " " + qsTr("%1 are covered by their plans.").arg(plans.join(", ")) : "")
            }
            color: Ui.text; font.pixelSize: Ui.fontSmall; wrapMode: Text.Wrap
        }
        PrimaryButton { quiet: true; flat: true; implicitHeight: 28; text: qsTr("Set prices"); icon: "tag"; onClicked: pane.showModels() }
    }

    SettingsCard {
        objectName: "usageEmpty"
        visible: pane.report !== null && !pane.some
        padding: 32
        EmptyState {
            icon: "gauge"
            title: pane.span === 1 ? qsTr("No usage today") : qsTr("No usage in the %1").arg(pane.lastDays)
            text: qsTr("Tokens show up here as soon as agents use a model.")
            actionText: pane.span < 30 ? qsTr("Show the last 30 days") : ""
            onAction: { pane.days = 30; pane.fetch(false) }
        }
    }
    ErrorBanner { text: pane.err; onDismissed: pane.err = "" }
}
