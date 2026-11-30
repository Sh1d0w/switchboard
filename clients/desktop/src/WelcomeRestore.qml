import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// First launch → Restore from a backup: a new, empty Switchboard (on this computer, or a
// server already running) takes a backup's place, then this app connects to it.
Flickable {
    id: wr
    property bool shown: false
    property string where: "here"  // here | server
    property string target: ""     // the server being restored into, once chosen
    property bool busy: false
    property string err: ""
    property bool plainSeen: false // the plain-http warning for target was shown
    property string addrText: ""
    signal back()

    visible: opacity > 0
    opacity: shown ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: Ui.slow; easing.type: Easing.InOutCubic } }
    contentHeight: Math.max(height, col.implicitHeight + 120)
    boundsBehavior: Flickable.StopAtBounds
    onShownChanged: if (shown) { target = ""; err = ""; busy = false; flow.reset() }

    function choose() {
        err = ""
        if (where === "here") {
            busy = true
            backend.startLocal((e) => { wr.busy = false; if (e) wr.err = e; else wr.target = "http://127.0.0.1:7777" })
            return
        }
        const u = backend.serverAddress(wr.addrText)
        if (!u) { err = qsTr("Enter the server's address, e.g. box.your-tailnet.ts.net or http://10.8.0.1:7777"); return }
        target = u; plainSeen = false
    }
    // the restored server is up: use it (the app restarts on a server elsewhere)
    function finish() {
        busy = true
        // (plain http to a name: its warning shows once, Continue again goes on)
        const done = (e, w) => { wr.busy = false; wr.err = e || w || ""; if (w) wr.plainSeen = true }
        if (where === "here") backend.runHere(done)
        else backend.connectTo(target, done, plainSeen)
    }

    ColumnLayout {
        id: col
        width: Math.min(560, parent.width - 64)
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(60, (wr.height - implicitHeight) / 2 - 20)
        spacing: 14
        transform: Translate { y: wr.shown ? 0 : 16; Behavior on y { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } } }

        Row {
            spacing: 6
            visible: flow.step !== "progress" && flow.step !== "done"
            Icon { name: "arrow-left"; size: 14; color: bHover.hovered ? Ui.strong : Ui.link; anchors.verticalCenter: parent.verticalCenter }
            Text { textFormat: Text.PlainText; text: wr.target ? qsTr("Somewhere else") : qsTr("Back"); color: bHover.hovered ? Ui.strong : Ui.link; font.pixelSize: Ui.fontSmall + 1 }
            HoverHandler { id: bHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: if (wr.target) { wr.target = ""; flow.reset() } else wr.back() }
        }
        Rectangle {
            width: 44; height: 44
            radius: Math.max(Ui.radius, 10)
            color: Ui.accentSoft
            Icon { anchors.centerIn: parent; name: "archive-restore"; size: 22; color: Ui.accent }
        }
        Text { textFormat: Text.PlainText; text: qsTr("Restore from a backup"); color: Ui.strong; font.pixelSize: 24; font.weight: Font.DemiBold }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: qsTr("A new Switchboard takes the place of the one you lost: projects, chats, memory, artifacts, settings, model keys and Git connections come back as they were at the backup.")
            color: Ui.muted; font.pixelSize: Ui.fontBody + 1; wrapMode: Text.Wrap; lineHeight: 1.2
        }

        // ---- where it runs ----
        ColumnLayout {
            visible: wr.target === ""
            Layout.fillWidth: true
            Layout.topMargin: 6
            spacing: 8
            FieldLabel { text: qsTr("Where should it run?") }
            Repeater {
                model: [
                    { key: "here", title: qsTr("On this computer"), body: qsTr("Switchboard starts here, restores the backup and runs in the background.") },
                    { key: "server", title: qsTr("On a server already running"), body: qsTr("A new, empty Switchboard on your mesh. No server yet? Set one up first (On a server → Set it up), then restore from its Settings → Backups.") }
                ]
                Rectangle {
                    id: opt
                    required property var modelData
                    readonly property bool chosen: wr.where === modelData.key
                    Layout.fillWidth: true
                    implicitHeight: oc.implicitHeight + 24
                    radius: Math.max(Ui.radius, 10)
                    color: chosen ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.08) : oh.hovered ? Ui.surface : "transparent"
                    border.color: chosen ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.6) : Ui.line
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                    Behavior on border.color { ColorAnimation { duration: Ui.fast } }
                    Behavior on implicitHeight { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                    HoverHandler { id: oh; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: if (!wr.busy) { wr.where = opt.modelData.key; wr.err = "" } }
                    ColumnLayout {
                        id: oc
                        x: 16; y: 12
                        width: parent.width - 32
                        spacing: 8
                        RowLayout {
                            spacing: 12
                            Rectangle {
                                Layout.alignment: Qt.AlignTop
                                Layout.topMargin: 2
                                width: 16; height: 16; radius: 8
                                color: opt.chosen ? Ui.accent : "transparent"
                                border.color: opt.chosen ? Ui.accent : Ui.muted
                                border.width: 1.5
                                Rectangle { anchors.centerIn: parent; visible: opt.chosen; width: 6; height: 6; radius: 3; color: Ui.accentText }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 3
                                Text { textFormat: Text.PlainText; text: opt.modelData.title; color: Ui.strong; font.pixelSize: Ui.fontBody + 1; font.weight: Font.DemiBold }
                                Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: opt.modelData.body; color: Ui.muted; font.pixelSize: Ui.fontBody; wrapMode: Text.Wrap }
                            }
                        }
                        Field {
                            id: addrField
                            visible: opt.chosen && opt.modelData.key === "server"
                            Layout.fillWidth: true
                            Layout.leftMargin: 28
                            placeholderText: qsTr("Server address, e.g. box.your-tailnet.ts.net or http://10.8.0.1:7777")
                            onTextChanged: wr.addrText = text
                            onAccepted: wr.choose()
                        }
                    }
                }
            }
            PrimaryButton { Layout.topMargin: 4; text: qsTr("Continue"); busy: wr.busy; enabled: wr.where === "here" || wr.addrText.trim() !== ""; onClicked: wr.choose() }
        }

        // ---- the backup ----
        Text {
            visible: wr.target !== ""
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: wr.where === "here" ? qsTr("Restoring into Switchboard on this computer.") : qsTr("Restoring into %1.").arg(wr.target)
            color: Ui.text; font.pixelSize: Ui.fontBody
        }
        RestoreFlow {
            id: flow
            objectName: "welcomeRestoreFlow"
            visible: wr.target !== ""
            Layout.fillWidth: true
            baseUrl: wr.target
            onRestored: wr.finish()
        }
        Text {
            textFormat: Text.PlainText
            visible: wr.err !== ""
            Layout.fillWidth: true
            text: wr.err
            color: Ui.bad; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
        }
    }
}
