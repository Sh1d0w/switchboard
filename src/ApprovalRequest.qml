import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Another Owner device's confirmation card, popped up here (switchboard-core:
// docs/site/reference/client-contract.md, "Confirming a change"): what the server will run first,
// the requester's purpose as its claim, and the card's countdown on the server's clock. It never
// takes the keyboard (a key typed elsewhere can't answer it) and Approve waits 1.5 s.
Popup {
    id: dlg
    modal: true
    focus: false
    padding: 0
    closePolicy: Popup.NoClose // (Esc or a click outside would hide a card unanswered: Later is the way to put it off)
    anchors.centerIn: Overlay.overlay
    width: Math.min(500, (parent ? parent.width : 1000) - 80)
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.5) }
    background: Rectangle { color: Ui.raised; radius: Math.max(Ui.radius, 10); border.color: Ui.line }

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

    contentItem: ColumnLayout {
        spacing: 14

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 20
            Layout.bottomMargin: 0
            spacing: 12
            Icon { name: "shield-check"; size: 22; color: Ui.warn; Layout.alignment: Qt.AlignTop }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    objectName: "approvalTitle"
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: dlg.card ? qsTr("Approve a change from %1?").arg(dlg.card.device_name) : ""
                    color: Ui.strong
                    font.pixelSize: Ui.fontTitle
                    font.weight: Font.DemiBold
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("The server runs it only once an Owner device approves.")
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                }
            }
        }

        // what the server will run: the headline, never the requester's own words
        Rectangle {
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            Layout.preferredHeight: target.implicitHeight + 20
            radius: Math.max(Ui.smallRadius, 3)
            color: Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.55)
            border.width: 1
            border.color: Ui.line
            RowLayout {
                id: target
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 10
                Text {
                    textFormat: Text.PlainText
                    text: dlg.card ? dlg.card.method : ""
                    color: Ui.accent
                    font.pixelSize: Ui.fontBody
                    font.weight: Font.Bold
                    Layout.alignment: Qt.AlignTop
                }
                Text {
                    objectName: "approvalPath"
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    wrapMode: Text.WrapAnywhere
                    text: dlg.card ? dlg.card.path : ""
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody
                    font.weight: Font.DemiBold
                    font.family: Ui.mono
                }
            }
        }

        Text {
            objectName: "approvalClaim"
            textFormat: Text.PlainText // the requester's words
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            visible: !!dlg.card && dlg.card.purpose !== ""
            wrapMode: Text.Wrap
            color: Ui.text
            font.pixelSize: Ui.fontBody
            text: dlg.card ? qsTr("The requesting device says: “%1”").arg(dlg.card.purpose) : ""
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            spacing: 10
            visible: !dlg.ending
            Canvas {
                id: ring
                implicitWidth: 22; implicitHeight: 22
                readonly property real total: dlg.card ? Math.max(1, dlg.card.expires_at - dlg.card.created) : 1
                readonly property real value: dlg.card ? Math.max(0, Math.min(1, (dlg.card.expires_at - dlg.nowMs) / total)) : 0
                onValueChanged: requestPaint()
                onPaint: {
                    const c = getContext("2d"), r = width / 2 - 2
                    c.reset()
                    c.lineWidth = 2.5
                    c.lineCap = "round"
                    c.strokeStyle = Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.25)
                    c.beginPath(); c.arc(width / 2, height / 2, r, 0, 2 * Math.PI); c.stroke()
                    if (value > 0) {
                        c.strokeStyle = value < 0.2 ? Ui.warn : Ui.accent
                        c.beginPath(); c.arc(width / 2, height / 2, r, -Math.PI / 2, -Math.PI / 2 + 2 * Math.PI * value); c.stroke()
                    }
                }
            }
            Text {
                objectName: "approvalCountdown"
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: dlg.card ? qsTr("%1 left to answer").arg(dlg.left(dlg.card.expires_at - dlg.nowMs)) : ""
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
            }
        }

        Text {
            objectName: "approvalEnding"
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            Layout.bottomMargin: 20
            visible: !!dlg.ending
            wrapMode: Text.Wrap
            color: Ui.strong
            font.pixelSize: Ui.fontBody
            font.weight: Font.DemiBold
            text: dlg.endingText
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 20
            Layout.topMargin: 2
            spacing: 10
            visible: !dlg.ending
            PrimaryButton {
                objectName: "approvalLater"
                quiet: true
                flat: true
                text: qsTr("Later")
                enabled: !dlg.busy
                onClicked: {
                    const id = dlg.card.id
                    if (dlg.reviewId === id) dlg.reviewId = ""
                    backend.deferApproval(id)
                }
            }
            Item { Layout.fillWidth: true }
            RowLayout { // "1 of 3", soonest-expiring first
                visible: dlg.queue.length > 1
                spacing: 2
                IconButton { icon: "chevron-left"; enabled: dlg.pos > 0; onClicked: dlg.pos-- }
                Text {
                    objectName: "approvalQueue"
                    textFormat: Text.PlainText
                    text: qsTr("%1 of %2").arg(dlg.pos + 1).arg(dlg.queue.length)
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                }
                IconButton { icon: "chevron-right"; enabled: dlg.pos < dlg.queue.length - 1; onClicked: dlg.pos++ }
            }
            Item { Layout.fillWidth: true }
            PrimaryButton {
                objectName: "approvalDeny"
                quiet: true
                text: qsTr("Deny")
                enabled: !dlg.busy
                onClicked: dlg.answer(false)
            }
            PrimaryButton {
                objectName: "approvalApprove"
                text: qsTr("Approve")
                enabled: dlg.armed && !dlg.busy
                busy: dlg.busy
                onClicked: dlg.answer(true)
            }
        }
    }
}
