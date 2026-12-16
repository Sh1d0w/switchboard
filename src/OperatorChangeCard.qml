import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A change Operator proposes (switchboard-core: docs/site/reference/operator.md, "Proposal"):
// what changes where (the server's own words), the change as a diff, what it does, a red line
// when it sends data somewhere new, then Operator's one-line note, dimmed. Approve / Deny
// while it waits, else how it ended. No approve-all: one card, one answer.
// A message for a chat (kind send_message) shows its text whole instead of a diff: every line
// of it, wrapped, as plain text (it is the model's, and it is what Approve sends).
//   OperatorChangeCard { proposal: msg.meta; width: 640 }
Rectangle {
    id: card
    objectName: "operatorChange"
    property var proposal: ({})
    readonly property string phase: proposal.state || "waiting" // waiting, applied, denied, stale, expired, cancelled, failed
    readonly property bool waiting: phase === "waiting"
    readonly property var target: proposal.target || ({})
    readonly property bool message: proposal.kind === "send_message"
    property bool busy: false // an answer is on its way

    implicitHeight: col.implicitHeight + 26
    radius: Math.max(Ui.radius, 12)
    color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, waiting ? 0.07 : 0.03)
    border.color: waiting ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.45) : Ui.line
    Behavior on color { ColorAnimation { duration: Ui.normal } }

    function answer(a) {
        if (busy)
            return
        busy = true
        backend.answerProposal(proposal.id, a, () => card.busy = false)
    }

    ColumnLayout {
        id: col
        x: 16; y: 13
        width: parent.width - 32
        spacing: 8
        RowLayout { // what it changes, and where
            Layout.fillWidth: true
            spacing: 8
            Icon { name: "headset"; size: 16; color: Ui.accent; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
            Text {
                objectName: "changeTitle"
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: card.proposal.title || ""
                color: Ui.strong
                font.pixelSize: Ui.fontBody
                font.weight: Font.DemiBold
            }
            Text { // (the name is clipped by the server: the id says which one it is)
                objectName: "changeTarget"
                visible: text !== ""
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: 2
                textFormat: Text.PlainText
                text: card.target.id || ""
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
                font.family: Ui.mono
            }
        }
        Repeater { // the change, field by field: before (red), after (green)
            model: card.proposal.changes || []
            delegate: ColumnLayout {
                id: change
                required property var modelData
                Layout.fillWidth: true
                spacing: 2
                Text {
                    textFormat: Text.PlainText
                    text: change.modelData.label || change.modelData.field || ""
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                }
                Rectangle { // a message: all of it, as it will be sent (nothing before it to show)
                    objectName: "changeMessage"
                    visible: card.message
                    Layout.fillWidth: true
                    implicitHeight: messageText.implicitHeight + 16
                    radius: Ui.smallRadius
                    color: Ui.accentSoft
                    border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.25)
                    TextEdit { // (selectable: the user may copy it)
                        id: messageText
                        objectName: "changeMessageText"
                        x: 10; y: 8
                        width: parent.width - 20
                        readOnly: true
                        selectByMouse: true
                        activeFocusOnTab: false
                        textFormat: TextEdit.PlainText // (the model's words, never markup)
                        wrapMode: TextEdit.Wrap
                        text: card.message && change.modelData.after !== undefined && change.modelData.after !== null ? String(change.modelData.after) : ""
                        color: Ui.strong
                        selectionColor: Ui.accent
                        font.pixelSize: Ui.fontBody
                    }
                }
                Repeater {
                    model: card.message ? [] : [{ sign: "−", text: change.modelData.before, tint: Ui.bad, name: "changeBefore" },
                            { sign: "+", text: change.modelData.after, tint: Ui.ok, name: "changeAfter" }]
                    delegate: Rectangle {
                        required property var modelData
                        objectName: modelData.name
                        readonly property string value: modelData.text === undefined || modelData.text === null ? "" : String(modelData.text)
                        Layout.fillWidth: true
                        implicitHeight: diffLine.implicitHeight + 8
                        radius: Ui.smallRadius
                        color: Qt.rgba(modelData.tint.r, modelData.tint.g, modelData.tint.b, 0.12)
                        Text {
                            id: diffLine
                            x: 8; y: 4
                            width: parent.width - 16
                            textFormat: Text.PlainText
                            wrapMode: Text.WrapAnywhere
                            text: parent.modelData.sign + " " + (parent.value !== "" ? parent.value : qsTr("(none)"))
                            color: parent.modelData.tint
                            font.pixelSize: Ui.fontSmall + 1
                            font.family: Ui.mono
                        }
                    }
                }
            }
        }
        Repeater { // what it does
            model: card.proposal.effects || []
            delegate: Text {
                required property string modelData
                objectName: "changeEffect"
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: modelData
                color: Ui.muted
                font.pixelSize: Ui.fontSmall + 1
            }
        }
        RowLayout { // it sends data somewhere new
            objectName: "changeWarning"
            visible: (card.proposal.warning || "") !== ""
            Layout.fillWidth: true
            spacing: 6
            Icon { name: "triangle-alert"; size: 14; color: Ui.bad; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: card.proposal.warning || ""
                color: Ui.bad
                font.pixelSize: Ui.fontSmall + 1
            }
        }
        Text { // the model's own words: last, dimmed, one line
            objectName: "changeNote"
            visible: (card.proposal.note || "") !== ""
            Layout.fillWidth: true
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: qsTr("Operator: %1").arg(card.proposal.note || "")
            color: Ui.muted
            opacity: 0.85
            font.pixelSize: Ui.fontSmall
            font.italic: true
        }
        RowLayout {
            visible: card.waiting
            spacing: 8
            PrimaryButton { objectName: "changeApprove"; text: qsTr("Approve"); icon: "check"; busy: card.busy; enabled: !card.busy; onClicked: card.answer("approve") }
            PrimaryButton { objectName: "changeDeny"; text: qsTr("Deny"); quiet: true; enabled: !card.busy; onClicked: card.answer("deny") }
        }
        RowLayout { // how it ended
            visible: !card.waiting
            spacing: 6
            Chip {
                objectName: "changeState"
                readonly property string phase: card.phase
                icon: phase === "applied" ? "check" : phase === "failed" ? "circle-alert" : phase === "denied" ? "x" : ""
                text: ({ applied: qsTr("Applied"), denied: qsTr("Denied"), stale: qsTr("Not applied: something changed since"),
                         expired: qsTr("Expired"), cancelled: qsTr("Cancelled"), failed: qsTr("Failed") })[phase] || phase
                tint: phase === "applied" ? Ui.ok : phase === "failed" ? Ui.bad : phase === "stale" ? Ui.warn : Ui.muted
                filled: true
                implicitHeight: 22
            }
            Text {
                visible: card.phase === "failed" && (card.proposal.error || "") !== ""
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: card.proposal.error || ""
                color: Ui.bad
                font.pixelSize: Ui.fontSmall
            }
        }
    }
}
