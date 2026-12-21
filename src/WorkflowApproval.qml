import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// An agent proposes a workflow, or a change to one (switchboard-core: workflow_save). Nothing is
// saved until the user approves what it changes; a workflow saved since the agent read it isn't
// overwritten (the outcome says "stale").
Rectangle {
    id: card
    property var meta: ({})
    property bool pending: false
    property string status: "pending"
    readonly property var changes: meta.changes || []
    readonly property var problems: meta.problems || []
    readonly property var blocks: ((meta.graph || {}).blocks || []).filter(b => b.kind === "agent")
    implicitHeight: col.implicitHeight + 28
    radius: Math.max(Ui.radius, 12)
    color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, pending ? 0.07 : 0.03)
    border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, pending ? 0.45 : 0.18)

    ColumnLayout {
        id: col
        x: 16; y: 14
        width: parent.width - 32
        spacing: 9
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Icon { name: "workflow"; size: 15; color: Ui.accent }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: card.meta.op === "edit" ? qsTr("The agent wants to change the workflow “%1”").arg(card.meta.name || "")
                                              : qsTr("The agent wants to create the workflow “%1”").arg(card.meta.name || "")
                color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            Tag { visible: card.meta.op === "edit"; text: qsTr("from rev %1").arg(card.meta.rev || 0); mono: true }
        }
        Text {
            visible: !!card.meta.reason
            Layout.fillWidth: true
            textFormat: Text.PlainText // agent-written
            text: card.meta.reason || ""
            color: Ui.text; font.pixelSize: Ui.fontSmall + 1
            wrapMode: Text.Wrap
        }
        Text { // a new one: its agent blocks in order
            visible: card.meta.op !== "edit" && card.blocks.length > 0
            Layout.fillWidth: true
            textFormat: Text.PlainText
            text: card.blocks.map(b => b.title || b.id).join("  →  ")
            color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
            wrapMode: Text.Wrap
        }
        Rectangle {
            visible: card.changes.length > 0
            Layout.fillWidth: true
            implicitHeight: lines.implicitHeight + 16
            radius: Math.max(Ui.smallRadius, 8)
            color: Ui.sidebar
            border.color: Ui.line
            Column {
                id: lines
                x: 10; y: 8
                width: parent.width - 20
                spacing: 3
                Repeater {
                    model: card.changes
                    Text {
                        required property string modelData
                        readonly property string k: /^(added|new)\b/i.test(modelData) ? "+" : /^removed\b/i.test(modelData) ? "-" : "~"
                        width: lines.width
                        textFormat: Text.PlainText // agent-written titles
                        text: k + "  " + modelData
                        wrapMode: Text.Wrap
                        color: k === "+" ? Ui.ok : k === "-" ? Ui.bad : Ui.text
                        font.family: Ui.mono; font.pixelSize: Ui.fontSmall + 1
                    }
                }
            }
        }
        Repeater { // what keeps it from running: saved as a draft
            model: card.problems
            RowLayout {
                required property var modelData
                Layout.fillWidth: true
                spacing: 6
                Icon { name: "triangle-alert"; size: 13; color: Ui.warn; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: (modelData.block ? modelData.block + ": " : modelData.edge ? modelData.edge + ": " : "") + (modelData.message || "")
                    color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
                    wrapMode: Text.Wrap
                }
            }
        }
        RowLayout {
            visible: card.pending
            spacing: 8
            PrimaryButton {
                objectName: "workflowApprove"
                text: card.problems.length > 0 ? qsTr("Save as draft") : qsTr("Save workflow"); icon: "check"
                onClicked: backend.answer(card.meta.id, "approve")
            }
            PrimaryButton { text: qsTr("Decline"); quiet: true; onClicked: backend.answer(card.meta.id, "deny") }
        }
        Row {
            visible: !card.pending
            spacing: 6
            readonly property string outcome: card.meta.outcome || (card.status === "approved" ? "saved" : card.status === "declined" ? "declined" : "")
            Icon {
                name: parent.outcome === "saved" ? "check" : "x"
                size: 13
                color: parent.outcome === "saved" ? Ui.ok : ["stale", "failed"].includes(parent.outcome) ? Ui.bad : Ui.muted
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                textFormat: Text.PlainText
                readonly property string outcome: parent.outcome
                text: outcome === "saved" ? qsTr("Saved · open it in the Control Room")
                    : outcome === "stale" ? qsTr("Not saved: the workflow was saved after the agent read it")
                    : outcome === "failed" ? qsTr("Not saved: %1").arg(card.meta.message || "")
                    : outcome === "declined" ? qsTr("Declined") : qsTr("Answered")
                color: outcome === "saved" ? Ui.ok : Ui.muted
                font.pixelSize: Ui.fontSmall + 1
                TapHandler { enabled: parent.outcome === "saved"; onTapped: backend.openControlRoom("workflow", card.meta.workflow_id || "") }
                HoverHandler { enabled: parent.outcome === "saved"; cursorShape: Qt.PointingHandCursor }
            }
        }
    }
}
