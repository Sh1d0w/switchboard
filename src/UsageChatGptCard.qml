import QtQuick
import QtQuick.Layouts

// The ChatGPT plan's part of Settings → Usage (GET /usage/report's chatgpt_plan). OpenAI tells
// an app only that a limit was reached, so there is no share, window or reset time to show.
SettingsCard {
    id: card
    property var plan: ({})
    property real now: 0         // the server's clock, ms
    property string period: ""   // what the counts cover: "in the last 7 days"
    property var tokens: (n) => String(n)
    property var count: (n) => String(n)
    signal settings()
    readonly property bool lost: plan.state === "reconnect"
    readonly property bool unconfirmed: !lost && plan.consent === false
    readonly property bool limited: !unconfirmed && plan.state === "limit"
    readonly property color tint: lost ? Ui.bad : limited || unconfirmed ? Ui.warn : Ui.ok
    spacing: 12

    function clock(ms) {
        const t = new Date(ms), at = Qt.formatTime(t, "HH:mm")
        return t.toDateString() === new Date(now).toDateString() ? qsTr("today at %1").arg(at) : qsTr("%1 at %2").arg(t.toLocaleDateString(Qt.locale(), "ddd d MMM")).arg(at)
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 7
        Icon { name: "bot"; size: 14; color: Ui.strong }
        Text {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            text: card.plan.name || ""
            elide: Text.ElideRight
            color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
        }
        Icon { name: card.lost ? "unplug" : card.unconfirmed ? "circle-help" : card.limited ? "gauge" : "circle-check"; size: 13; color: card.tint }
        Text {
            objectName: "chatGptUsageState"
            textFormat: Text.PlainText
            text: card.lost ? qsTr("Sign in again") : card.unconfirmed ? qsTr("Not confirmed") : card.limited ? qsTr("Usage limit reached") : qsTr("Working")
            color: Ui.text; font.pixelSize: Ui.fontSmall
        }
    }
    Flow {
        Layout.fillWidth: true
        spacing: 6
        Repeater {
            model: [[card.count(card.plan.requests || 0), card.plan.requests === 1 ? qsTr("request") : qsTr("requests")], [card.tokens(card.plan.tokens || 0), qsTr("tokens %1").arg(card.period)]]
            Row {
                required property var modelData
                spacing: 6
                Text { id: figure; textFormat: Text.PlainText; text: modelData[0]; color: Ui.strong; font.pixelSize: Ui.fontTitle; font.weight: Font.DemiBold }
                Text { anchors.baseline: figure.baseline; textFormat: Text.PlainText; text: modelData[1]; color: Ui.text; font.pixelSize: Ui.fontBody; rightPadding: 12 }
            }
        }
    }
    Text {
        objectName: "chatGptLastLimit"
        visible: card.plan.last_limit_at > 0
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: visible ? qsTr("Last hit a limit %1.").arg(card.clock(card.plan.last_limit_at)) : ""
        color: Ui.text; font.pixelSize: Ui.fontBody
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 12
        Text {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: qsTr("Counted by Switchboard. OpenAI doesn't tell apps how much of a plan is used or when a limit ends.")
            color: Ui.text; opacity: 0.85; font.pixelSize: Ui.fontSmall
        }
        PrimaryButton {
            objectName: "chatGptUsageAction"
            quiet: true; implicitHeight: 28
            text: card.lost ? qsTr("Reconnect") : card.unconfirmed ? qsTr("Confirm in Models") : qsTr("Manage usage")
            trailingIcon: card.lost || card.unconfirmed ? "arrow-right" : "external-link"
            onClicked: card.lost || card.unconfirmed ? card.settings() : backend.openLink(card.plan.usage_url)
        }
    }
}
