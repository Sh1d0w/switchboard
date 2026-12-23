import QtQuick
import QtQuick.Layouts
import "usage.js" as Usage

// A Claude subscription's limits as Anthropic last reported them (GET /usage/report's plans).
// Only the windows a reply named are drawn, and never a percentage from our own token counts.
SettingsCard {
    id: card
    property var plan: ({ name: "", read_at: 0, windows: [] })
    property real now: 0              // the server's clock, ms
    property bool modelFilter: false  // the page shows some models only (the limits count them all)
    property var tokens: (n) => String(n)
    readonly property bool read: plan.read_at > 0
    readonly property var windows: Usage.planWindows(plan, now)
    readonly property bool stale: windows.some(w => w.reset)
    readonly property bool limited: windows.some(w => w.limited)
    spacing: 12

    function span(ms) {
        const min = Math.max(1, Math.round(ms / 60000)), h = Math.floor(min / 60), d = Math.floor(h / 24)
        return d > 0 ? qsTr("%1 d %2 h").arg(d).arg(h % 24) : h > 0 ? qsTr("%1 h %2 min").arg(h).arg(min % 60) : qsTr("%1 min").arg(min)
    }
    function ago(ms) {
        const min = Math.floor(ms / 60000), h = Math.floor(min / 60)
        return min < 1 ? qsTr("just now") : h < 1 ? qsTr("%1 min ago").arg(min) : h < 48 ? qsTr("%1 h ago").arg(h) : qsTr("%1 d ago").arg(Math.floor(h / 24))
    }
    function clock(ms) { // "today at 17:00", "Fri 25 Dec at 09:00"
        const t = new Date(ms), at = Qt.formatTime(t, "HH:mm")
        return t.toDateString() === new Date(now).toDateString() ? qsTr("today at %1").arg(at) : qsTr("%1 at %2").arg(t.toLocaleDateString(Qt.locale(), "ddd d MMM")).arg(at)
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 7
        Icon { name: "sparkles"; size: 14; color: Ui.strong }
        Text {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            text: qsTr("%1 plan limits").arg(card.plan.name)
            elide: Text.ElideRight
            color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
        }
        Icon { name: !card.read ? "circle-dashed" : card.stale ? "history" : "circle-check"; size: 13; color: card.read && !card.stale ? Ui.ink(Ui.ok) : Ui.text }
        Text {
            objectName: "planSource"
            textFormat: Text.PlainText
            text: !card.read ? qsTr("No reading yet") : (card.stale ? qsTr("Last reading %1") : qsTr("Reported by Anthropic, %1")).arg(card.ago(card.now - card.plan.read_at))
            color: Ui.text; font.pixelSize: Ui.fontSmall
        }
    }
    GridLayout {
        visible: card.read
        Layout.fillWidth: true
        columns: card.windows.length > 1 && card.width >= 520 ? 2 : 1
        columnSpacing: 28
        rowSpacing: 14
        Repeater {
            model: card.windows.length // (the clock moves them four times a minute)
            ColumnLayout {
                id: win
                required property int index
                readonly property var modelData: card.windows[index] || { key: "", percent: 0, resetsAt: 0, left: 0, passed: 0, reset: true, level: "" }
                readonly property color tint: modelData.level === "bad" ? Ui.bad : modelData.level === "warn" ? Ui.warn : Ui.alike(Ui.accent, Ui.warn) ? Ui.link : Ui.accent
                objectName: "planWindow"
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                spacing: 7
                RowLayout {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 20
                    spacing: 4
                    Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: win.modelData.key === "5h" ? qsTr("5-hour window") : qsTr("Weekly window"); color: Ui.text; font.pixelSize: Ui.fontBody }
                    Text {
                        textFormat: Text.PlainText
                        // (no rounding up to a limit that isn't reached)
                        text: win.modelData.reset ? qsTr("Reset %1").arg(card.clock(win.modelData.resetsAt)) : Math.floor(win.modelData.percent) + "%"
                        color: win.modelData.reset ? Ui.text : win.modelData.level === "" ? Ui.strong : Ui.ink(win.tint)
                        font.pixelSize: win.modelData.reset ? Ui.fontBody : Ui.fontLarge + 1
                        font.weight: win.modelData.reset ? Font.Normal : Font.DemiBold
                    }
                    Text { visible: !win.modelData.reset; Layout.alignment: Qt.AlignBaseline; textFormat: Text.PlainText; text: qsTr("used"); color: Ui.text; font.pixelSize: Ui.fontSmall }
                }
                Item {
                    Layout.fillWidth: true
                    implicitHeight: 12
                    Meter { y: 2; width: parent.width; implicitHeight: 8; radius: 4; share: win.modelData.reset ? 0 : win.modelData.percent / 100; fill: win.tint }
                    Rectangle { // how much of the window has passed
                        visible: !win.modelData.reset
                        x: Math.round(parent.width * win.modelData.passed) - 1
                        width: 2; height: 12; radius: 1
                        color: Ui.strong
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: win.modelData.reset ? qsTr("A new reading comes with the next request") : qsTr("Resets %1").arg(card.clock(win.modelData.resetsAt))
                        elide: Text.ElideRight
                        color: Ui.text; font.pixelSize: Ui.fontSmall
                    }
                    Text { visible: !win.modelData.reset; textFormat: Text.PlainText; text: qsTr("in %1").arg(card.span(win.modelData.left)); color: Ui.text; font.pixelSize: Ui.fontSmall }
                }
            }
        }
    }
    Flow {
        visible: !card.read
        Layout.fillWidth: true
        spacing: 6
        Repeater {
            model: [[card.tokens(card.plan.tokens_5h || 0), qsTr("tokens in the last 5 hours")], [card.tokens(card.plan.tokens_7d || 0), qsTr("in 7 days")]]
            Row {
                required property var modelData
                spacing: 6
                Text { id: figure; textFormat: Text.PlainText; text: modelData[0]; color: Ui.strong; font.pixelSize: Ui.fontLarge + 1; font.weight: Font.DemiBold }
                Text { anchors.baseline: figure.baseline; textFormat: Text.PlainText; text: modelData[1]; color: Ui.text; font.pixelSize: Ui.fontBody; rightPadding: 12 }
            }
        }
    }
    Text {
        Layout.fillWidth: true
        visible: text !== ""
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: !card.read ? qsTr("Counted by Switchboard. Anthropic doesn't publish the plan's token allowance, so this can't be shown as a share of the limit. Percentages appear after the next request on this plan.")
            : card.limited ? qsTr("Chats on this plan move to their project's fallback model, or wait if it has none.")
            : card.windows.every(w => w.reset) ? ""
            : card.modelFilter ? qsTr("Limits count every model on this plan. The mark shows how much of the window has passed.")
            : qsTr("The mark on each bar shows how much of the window has passed.")
        color: Ui.text; opacity: 0.85; font.pixelSize: Ui.fontSmall
    }
}
