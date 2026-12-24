import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Another Owner device's confirmation card, popped up here (switchboard-core:
// docs/site/reference/client-contract.md, "Confirming a change"): what the server will run first,
// the requester's purpose as its claim, and the card's countdown on the server's clock. Focus
// starts on Later, and for 1.5 s nothing answers it but Esc (Later): neither Approve nor a key
// that was meant for the chat under it.
ModalFrame {
    id: dlg
    size: "small"
    titleName: "approvalTitle"
    title: card ? qsTr("Approve a change from %1?").arg(card.device_name) : ""
    initialFocus: laterButton
    footerShown: !ending
    function pressEscape() { if (card && !ending && !busy) later() } // (never an answer)
    function later() {
        const id = card.id
        if (reviewId === id) reviewId = ""
        backend.deferApproval(id)
    }

    // the cards to pop: not put off, not answered here (the list catches up a moment later)
    readonly property var queue: backend.approvalRequests.filter(c => (!c.later || c.id === reviewId) && answered.indexOf(c.id) < 0)
    property string reviewId: "" // Review (Security, Needs you) or a notification's click: shown even when put off
    property var answered: []
    property int pos: 0
    // a card that ended while on screen: its final state, for a moment
    property var ending: null
    property string endingText: ""
    property bool holding: false
    property string expiryAsked: ""
    property bool busy: false
    property bool armed: false
    property real nowMs: Date.now() + backend.clockOffset

    readonly property var card: ending ? ending : (queue.length ? queue[Math.min(pos, queue.length - 1)] : null)
    readonly property bool blocked: backend.confirmWaiting || backend.securityGate !== ""
    visible: !!card && !blocked

    function review(id) {
        reviewId = id
        const i = queue.findIndex(c => c.id === id)
        if (i >= 0) pos = i
        else backend.refreshApprovals()
    }
    function left(ms) {
        const s = Math.max(0, Math.ceil(ms / 1000))
        return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0")
    }
    function endText(status, by, from) {
        if (status === "approved") return by ? qsTr("Approved on %1").arg(by) : qsTr("Approved on another device")
        if (status === "denied") return by ? qsTr("Denied on %1").arg(by) : qsTr("Denied on another device")
        if (status === "cancelled") return qsTr("%1 cancelled this request").arg(from)
        if (status === "used") return qsTr("Already approved and used")
        if (status === "expired") return qsTr("Expired")
        return qsTr("No longer waiting")
    }
    function finish(c, text) {
        ending = c
        endingText = text
        endTimer.restart()
    }
    function answer(approve) {
        const c = card
        busy = true
        backend.answerConfirmation(c.id, approve, err => {
            busy = false
            if (err) {
                // (the server's refusal is the card's end: expired, or answered elsewhere)
                finish(c, /expire/i.test(err) ? qsTr("Expired") : /already|not pending|answered/i.test(err) ? qsTr("Already answered on another device") : err)
                return
            }
            answered = answered.concat([c.id])
            if (reviewId === c.id) reviewId = ""
            backend.toast(approve ? qsTr("Approved — %1's change runs now").arg(c.device_name) : qsTr("Denied — %1's change won't run").arg(c.device_name))
        })
    }

    // (a list re-read gives the same card a new object: only another card re-arms the guard)
    readonly property string cardId: card ? card.id : ""
    onCardIdChanged: {
        if (!card || ending) return
        armed = false
        armTimer.restart()
    }
    onQueueChanged: if (pos >= queue.length) pos = Math.max(0, queue.length - 1)
    onVisibleChanged: if (visible) { nowMs = Date.now() + backend.clockOffset; armed = false; armTimer.restart() }

    Timer { id: armTimer; interval: 1500; onTriggered: dlg.armed = true }
    Timer { id: endTimer; interval: 3000; onTriggered: { dlg.ending = null; dlg.endingText = ""; dlg.holding = false } }
    Timer {
        interval: 1000; repeat: true; running: dlg.visible
        onTriggered: {
            dlg.nowMs = Date.now() + backend.clockOffset
            // 0:00: the server says how it ended (it decides, not this clock)
            if (dlg.card && !dlg.ending && dlg.card.expires_at <= dlg.nowMs && dlg.expiryAsked !== dlg.card.id) {
                dlg.expiryAsked = dlg.card.id
                backend.refreshApprovals()
            }
        }
    }
    Connections {
        target: backend
        function onApprovalReview(id) { dlg.review(id) }
        function onApprovalLeaving(id) {
            if (dlg.answered.indexOf(id) >= 0 || !dlg.visible || !dlg.card || dlg.card.id !== id || dlg.ending) return
            dlg.finish(dlg.card, qsTr("No longer waiting"))
            dlg.holding = true // (until the server says how it ended)
        }
        function onApprovalEnded(id, status, by) {
            if (dlg.reviewId === id) dlg.reviewId = ""
            if (dlg.answered.indexOf(id) >= 0 || !dlg.visible || !dlg.card || dlg.card.id !== id || (dlg.ending && !dlg.holding)) return
            dlg.holding = false
            dlg.finish(dlg.card, dlg.endText(status, by, dlg.card.device_name))
        }
    }

    // what the server will run: the headline, never the requester's own words
    ColumnLayout {
        Layout.fillWidth: true
        spacing: 6
        Text {
            objectName: "approvalPath"
            textFormat: Text.PlainText
            Layout.fillWidth: true
            wrapMode: Text.WrapAnywhere
            text: dlg.card ? dlg.card.method + " " + dlg.card.path : ""
            color: Ui.strong
            font.pixelSize: Ui.fontBody
            font.family: Ui.mono
        }
        Text {
            objectName: "approvalClaim"
            textFormat: Text.PlainText // the requester's words
            Layout.fillWidth: true
            visible: !!dlg.card && dlg.card.purpose !== ""
            wrapMode: Text.Wrap
            color: Ui.text
            font.pixelSize: Ui.fontBody
            text: dlg.card ? qsTr("The device says: “%1”").arg(dlg.card.purpose) : ""
        }
    }
    Text {
        objectName: "approvalCountdown"
        textFormat: Text.PlainText
        Layout.fillWidth: true
        Layout.topMargin: 4
        visible: !dlg.ending
        wrapMode: Text.Wrap
        text: dlg.card ? qsTr("The server runs it only once an Owner device approves. %1 left to answer.").arg(dlg.left(dlg.card.expires_at - dlg.nowMs)) : ""
        color: Ui.secondary
        font.pixelSize: Ui.fontBody
    }
    Text {
        objectName: "approvalEnding"
        textFormat: Text.PlainText
        Layout.fillWidth: true
        Layout.topMargin: 4
        Layout.bottomMargin: 20
        visible: !!dlg.ending
        wrapMode: Text.Wrap
        color: Ui.strong
        font.pixelSize: Ui.fontBody
        font.weight: Font.DemiBold
        text: dlg.endingText
    }

    footer: [
        PrimaryButton {
            objectName: "approvalDeny"
            quiet: true
            text: qsTr("Deny")
            enabled: !dlg.busy
            onClicked: dlg.answer(false)
            function pressKey(e) { if (dlg.armed && !e.isAutoRepeat) clicked() }
        },
        PrimaryButton {
            objectName: "approvalApprove"
            text: qsTr("Approve")
            enabled: dlg.armed && !dlg.busy
            busy: dlg.busy
            onClicked: dlg.answer(true)
        }
    ]
    footerStart: [
        PrimaryButton {
            id: laterButton
            objectName: "approvalLater"
            quiet: true
            text: qsTr("Later")
            enabled: !dlg.busy
            onClicked: dlg.later()
            function pressKey(e) { if (dlg.armed && !e.isAutoRepeat && !busy) clicked() } // (typed as it popped up: not an answer)
        },
        RowLayout { // "1 of 3", soonest-expiring first
            visible: dlg.queue.length > 1
            spacing: 2
            IconButton { icon: "chevron-left"; tip: qsTr("Previous request"); enabled: dlg.pos > 0; opacity: enabled ? 1 : 0.45; onClicked: dlg.pos-- }
            Text {
                objectName: "approvalQueue"
                textFormat: Text.PlainText
                text: qsTr("%1 of %2").arg(dlg.pos + 1).arg(dlg.queue.length)
                color: Ui.secondary
                font.pixelSize: Ui.fontBody
            }
            IconButton { icon: "chevron-right"; tip: qsTr("Next request"); enabled: dlg.pos < dlg.queue.length - 1; opacity: enabled ? 1 : 0.45; onClicked: dlg.pos++ }
        },
        Item { Layout.fillWidth: true }
    ]
}
