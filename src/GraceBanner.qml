import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The grace banner (canvas H): an upgraded server serves unpaired devices with a warning for
// 14 days (switchboard-core: security-model.md, "Every API caller is a paired device") —
// until it is claimed and the grace runs, or an Owner ends it early. The banner says how long
// grace has left (the server's grace_until against the server's clock, not this device's),
// counts the unpaired requests the audit log holds, and offers the two ways out: open
// Settings → Security, or Enforce now.
Rectangle {
    id: banner
    color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.12)
    border.color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.4)
    border.width: 1
    radius: Math.max(Ui.smallRadius, 3)
    visible: backend.securityMode === "grace" && !backend.graceExpired && backend.securityGate === ""
    implicitHeight: col.implicitHeight + 20

    // the unpaired requests the audit holds (GET /auth/audit's unpaired_* entries): the banner
    // asks for them while it shows
    onVisibleChanged: if (visible) backend.loadSecurityData()
    // (the days-left count: re-evaluated every minute while the banner shows, and whenever the
    // server's clock offset updates — Date.now() alone is not a binding dependency)
    property real nowMs: Date.now()
    Timer {
        interval: 60000
        repeat: true
        running: banner.visible
        onTriggered: banner.nowMs = Date.now()
    }
    // (the audit writes at most one unpaired row per hour, and its newest 200 rows can reach
    //  back weeks: the count is of separate hours, and the newest row's time is what says
    //  whether old clients are still about)
    readonly property int unpaired: {
        let n = 0
        for (const e of backend.securityAudit)
            if (String(e.action || "").startsWith("unpaired_")) n++
        return n
    }
    readonly property real lastUnpaired: {
        let ts = 0
        for (const e of backend.securityAudit)
            if (String(e.action || "").startsWith("unpaired_") && (e.ts || 0) > ts) ts = e.ts
        return ts
    }
    readonly property int daysLeft: {
        const until = backend.graceUntil
        if (until <= 0) return 0
        const now = nowMs + backend.clockOffset
        return Math.max(0, Math.ceil((until - now) / 86400000))
    }

    ColumnLayout {
        id: col
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: 14
        anchors.rightMargin: 10
        spacing: 2

        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Icon { name: "clock"; size: 16; color: Ui.warn }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: banner.daysLeft > 0
                    ? qsTr("This server is in its grace period: devices that haven't paired are still served. %1 day(s) until the planned end — the grace ends only when an Owner enforces it.").arg(banner.daysLeft)
                    : qsTr("This server is in its grace period: devices that haven't paired are still served. Its planned end is today — the grace ends only when an Owner enforces it.")
                color: Ui.strong
                font.pixelSize: Ui.fontSmall
            }
            PrimaryButton {
                quiet: true
                objectName: "graceSecurity"
                text: qsTr("Open Security")
                onClicked: {
                    backend.openSettings(12)
                }
            }
            PrimaryButton {
                objectName: "graceEnforce"
                text: qsTr("Enforce now")
                visible: backend.deviceScope === "owner" // (POST /auth/enforce is owner-only; a device would be refused)
                onClicked: backend.enforceSecurity(function (e) { if (e) backend.toast(e) })
            }
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: 26
            visible: banner.unpaired > 0
            // (what the number is: separate hours with unpaired requests among the audit's recent
            // rows — not a time window — and when the newest of them was)
            text: qsTr("Unpaired devices were last served %1, and in %2 separate hour(s) of the recent audit log — see Settings → Security.")
                      .arg(Qt.formatDateTime(new Date(banner.lastUnpaired), "d MMM, HH:mm")).arg(banner.unpaired)
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
        }
    }
}