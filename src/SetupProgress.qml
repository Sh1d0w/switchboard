import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

// The live progress of setting up a server or a machine over SSH (hostSetup): a timeline
// whose rail fills as steps finish, the step under way pulsing, ticks that pop in, and the
// two moments that need the user (a sudo password, a Tailscale or Headscale approval) sliding in where
// they're needed. One orchestrated entrance; motion otherwise only answers progress.
ColumnLayout {
    id: sp
    property string title: ""
    property string target: ""
    readonly property var steps: hostSetup.steps
    readonly property string state: hostSetup.state
    readonly property int finishedCount: steps.filter(s => s.state === "ok" || s.state === "skip").length
    readonly property real progress: steps.length ? finishedCount / steps.length : 0
    signal back()
    spacing: 14

    // ---- header: what's being set up, and how far along ----
    RowLayout {
        Layout.fillWidth: true
        spacing: 12
        Item { // a badge that becomes a tick when everything's done
            width: 36; height: 36
            Rectangle {
                id: badge
                anchors.centerIn: parent
                width: 36; height: 36; radius: height / 2
                color: sp.state === "failed" ? Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.16)
                     : sp.state === "done" ? Ui.accent : Ui.accentSoft
                Behavior on color { ColorAnimation { duration: Ui.slow } }
                Spinner { anchors.centerIn: parent; size: 18; running: sp.state === "running" }
                CheckMark {
                    anchors.centerIn: parent
                    scale: 1.4
                    shown: sp.state === "done" || sp.state === "failed"
                    cross: sp.state === "failed"
                    tint: sp.state === "done" ? Ui.accentText : Ui.bad
                }
                Icon { // waiting for the user (a password)
                    anchors.centerIn: parent
                    visible: sp.state === "sudo"
                    name: "key-round"
                    size: 18
                    color: Ui.warn
                }
            }
            Rectangle { // the moment it's done: one ring that spreads and fades
                id: ripple
                anchors.centerIn: parent
                width: 36; height: 36; radius: width / 2
                color: "transparent"
                border.color: Ui.accent
                border.width: 2
                opacity: 0
            }
            ParallelAnimation {
                id: celebrate
                NumberAnimation { target: ripple; property: "scale"; from: 1; to: 2.6; duration: 900; easing.type: Easing.OutCubic }
                NumberAnimation { target: ripple; property: "opacity"; from: 0.9; to: 0; duration: 900; easing.type: Easing.OutCubic }
                SequentialAnimation {
                    NumberAnimation { target: badge; property: "scale"; to: 1.18; duration: 160; easing.type: Easing.OutQuad }
                    NumberAnimation { target: badge; property: "scale"; to: 1; duration: 420; easing.type: Easing.OutBack }
                }
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Text {
                textFormat: Text.PlainText
                text: sp.state === "done" ? qsTr("All set") : sp.state === "failed" ? qsTr("Setup stopped") : sp.title
                color: Ui.strong; font.pixelSize: Ui.fontTitle; font.weight: Font.DemiBold
            }
            Text {
                textFormat: Text.PlainText
                text: sp.state === "done" ? qsTr("%1 is ready.").arg(sp.target)
                    : qsTr("On %1: %2 of %3 steps done").arg(sp.target).arg(sp.finishedCount).arg(sp.steps.length)
                color: Ui.muted; font.pixelSize: Ui.fontBody
            }
        }
    }
    Rectangle { // overall progress, with a sheen travelling over it while work goes on
        Layout.fillWidth: true
        height: 4; radius: height / 2
        color: Ui.line
        clip: true
        Rectangle {
            id: fill
            height: parent.height; radius: height / 2
            width: parent.width * sp.progress
            color: sp.state === "failed" ? Ui.bad : Ui.accent
            Behavior on width { NumberAnimation { duration: 600; easing.type: Easing.OutCubic } }
            Rectangle {
                id: sweep
                width: 60; height: parent.height
                visible: sp.state === "running"
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: "transparent" }
                    GradientStop { position: 0.5; color: Qt.rgba(1, 1, 1, 0.45) }
                    GradientStop { position: 1; color: "transparent" }
                }
                NumberAnimation on x { running: sp.state === "running" && sweep.visible; from: -60; to: fill.width + 60; duration: 1400; loops: Animation.Infinite }
            }
        }
    }

    // ---- the timeline ----
    Column {
        Layout.fillWidth: true
        Layout.topMargin: 4
        Repeater {
            // by position: an update changes rows in place (no rebuild, no replayed entrance)
            model: sp.steps.length
            Item {
                id: row
                required property int index
                readonly property var modelData: sp.steps[index] || ({ title: "", state: "wait", detail: "" })
                readonly property string st: modelData.state
                readonly property bool done: st === "ok" || st === "skip"
                readonly property bool last: index === sp.steps.length - 1
                width: parent.width
                height: Math.max(38, rowText.implicitHeight + 16)
                // the entrance: rows arrive one after another
                opacity: 0
                transform: Translate { id: slide; y: 8 }
                Component.onCompleted: enter.start()
                SequentialAnimation {
                    id: enter
                    PauseAnimation { duration: row.index * 45 }
                    ParallelAnimation {
                        NumberAnimation { target: row; property: "opacity"; to: 1; duration: Ui.slow; easing.type: Easing.OutCubic }
                        NumberAnimation { target: slide; property: "y"; to: 0; duration: Ui.slow; easing.type: Easing.OutCubic }
                    }
                }

                // rail to the next step: fills when this one is done
                Rectangle {
                    visible: !row.last
                    x: 11; y: 24
                    width: 2; height: row.height - 14
                    radius: width / 2
                    color: Ui.line
                    Rectangle {
                        width: parent.width; radius: width / 2
                        height: row.done ? parent.height : 0
                        color: Ui.accent
                        Behavior on height { NumberAnimation { duration: 420; easing.type: Easing.InOutCubic } }
                    }
                }
                // the node
                Item {
                    id: node
                    x: 0; y: 2
                    width: 24; height: 24
                    Rectangle { // a halo breathing around the step under way
                        id: halo
                        anchors.centerIn: parent
                        width: 24; height: 24; radius: height / 2
                        color: Ui.accent
                        opacity: 0
                        visible: row.st === "run"
                        SequentialAnimation on scale {
                            running: row.st === "run" && halo.visible; loops: Animation.Infinite
                            NumberAnimation { from: 0.8; to: 1.6; duration: 1100; easing.type: Easing.OutCubic }
                        }
                        SequentialAnimation on opacity {
                            running: row.st === "run" && halo.visible; loops: Animation.Infinite
                            NumberAnimation { from: 0.35; to: 0; duration: 1100; easing.type: Easing.OutCubic }
                        }
                    }
                    Rectangle {
                        id: dot
                        anchors.centerIn: parent
                        width: row.st === "wait" ? 12 : 22; height: width; radius: width / 2
                        color: row.st === "ok" ? Ui.accent : row.st === "skip" ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.35)
                             : row.st === "fail" ? Ui.bad : row.st === "run" ? Ui.bg : "transparent"
                        border.color: row.st === "wait" ? Ui.muted : row.st === "fail" ? Ui.bad : Ui.accent
                        border.width: row.st === "run" || row.st === "wait" ? 2 : 0
                        Behavior on width { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutBack } }
                        Behavior on color { ColorAnimation { duration: Ui.normal } }
                        Spinner { anchors.centerIn: parent; size: 12; running: row.st === "run" }
                        CheckMark {
                            anchors.centerIn: parent
                            shown: row.done || row.st === "fail"
                            cross: row.st === "fail"
                            tint: row.st === "skip" ? Ui.accentInk : row.st === "fail" ? "white" : Ui.accentText
                        }
                    }
                    SequentialAnimation { // a failed step shakes once
                        id: shake
                        loops: 1
                        NumberAnimation { target: node; property: "x"; to: -4; duration: 50 }
                        NumberAnimation { target: node; property: "x"; to: 4; duration: 70 }
                        NumberAnimation { target: node; property: "x"; to: -2; duration: 60 }
                        NumberAnimation { target: node; property: "x"; to: 0; duration: 50 }
                    }
                }
                onStChanged: if (st === "fail") shake.start()

                ColumnLayout {
                    id: rowText
                    x: 38; y: 5
                    width: parent.width - 38
                    spacing: 2
                    Text {
                        textFormat: Text.PlainText
                        text: row.modelData.title
                        color: row.st === "wait" ? Ui.muted : row.st === "fail" ? Ui.bad : Ui.strong
                        font.pixelSize: Ui.fontBody
                        font.weight: row.st === "run" ? Font.DemiBold : Font.Normal
                        Behavior on color { ColorAnimation { duration: Ui.normal } }
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        visible: text !== "" && row.st !== "wait"
                        text: row.modelData.detail && row.modelData.detail.toLowerCase() !== row.modelData.title.toLowerCase() ? row.modelData.detail : ""
                        color: Ui.muted
                        font.pixelSize: Ui.fontBody
                        wrapMode: Text.Wrap
                        opacity: visible ? 1 : 0
                        Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                    }
                }
            }
        }
    }

    // ---- moments that need the user: they slide in where they're needed ----
    Rectangle {
        id: sudoPanel
        Layout.fillWidth: true
        visible: sp.state === "sudo"
        implicitHeight: sudoCol.implicitHeight + 28
        radius: Ui.cardCorner
        color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.08)
        border.color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.45)
        onVisibleChanged: if (visible) { appear.start(); pw.text = ""; pw.forceActiveFocus() }
        opacity: 0
        transform: Translate { id: sudoSlide }
        ParallelAnimation {
            id: appear
            NumberAnimation { target: sudoPanel; property: "opacity"; from: 0; to: 1; duration: Ui.slow; easing.type: Easing.OutCubic }
            NumberAnimation { target: sudoSlide; property: "y"; from: 12; to: 0; duration: Ui.slow; easing.type: Easing.OutCubic }
        }
        ColumnLayout {
            id: sudoCol
            x: 14; y: 14
            width: parent.width - 28
            spacing: 10
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("Installing needs administrator rights on %1. Enter your password there for sudo; it's used for this setup only and not kept.").arg(sp.target)
                color: Ui.strong; font.pixelSize: Ui.fontBody; wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                // (the field is emptied as soon as the password is handed over)
                Field { id: pw; objectName: "sudoField"; Layout.fillWidth: true; echoMode: TextInput.Password; placeholderText: qsTr("Password on %1").arg(sp.target); onAccepted: if (text !== "") { hostSetup.giveSudoPassword(text); clear() } }
                PrimaryButton { objectName: "sudoContinue"; text: qsTr("Continue"); enabled: pw.text !== ""; onClicked: { hostSetup.giveSudoPassword(pw.text); pw.clear() } }
            }
        }
    }
    Rectangle {
        Layout.fillWidth: true
        visible: hostSetup.authUrl !== ""
        implicitHeight: authRow.implicitHeight + 24
        radius: Ui.cardCorner
        color: Ui.accentSoft
        border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.5)
        RowLayout {
            id: authRow
            x: 14; y: 12
            width: parent.width - 28
            spacing: 12
            Rectangle {
                id: authDot
                width: 10; height: 10; radius: height / 2
                color: Ui.accent
                SequentialAnimation on opacity { running: authDot.visible; loops: Animation.Infinite; NumberAnimation { to: 0.25; duration: 700 } NumberAnimation { to: 1; duration: 700 } }
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("Approve it in the browser tab that opened. This continues by itself.")
                color: Ui.strong; font.pixelSize: Ui.fontBody; wrapMode: Text.Wrap
            }
            PrimaryButton { quiet: true; text: qsTr("Open again"); onClicked: backend.openLink(hostSetup.authUrl) }
        }
    }
    // Tailnet Lock: the new computer waits for one of the tailnet's signing devices to sign it
    Rectangle {
        objectName: "setupSignCard"
        Layout.fillWidth: true
        visible: hostSetup.signCommand !== ""
        implicitHeight: signCol.implicitHeight + 24
        radius: Ui.cardCorner
        color: Ui.accentSoft
        border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.5)
        ColumnLayout {
            id: signCol
            x: 14; y: 12
            width: parent.width - 28
            spacing: 10
            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                Rectangle {
                    id: signDot
                    width: 10; height: 10; radius: height / 2
                    color: Ui.accent
                    SequentialAnimation on opacity { running: signDot.visible; loops: Animation.Infinite; NumberAnimation { to: 0.25; duration: 700 } NumberAnimation { to: 1; duration: 700 } }
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: qsTr("%1 has no connection until one of your signing devices signs it. Run this on a signing device (Tailscale's admin console gives the command too: Machines, the locked-out device, Sign machine). Setup continues by itself once it's signed.").arg(sp.target)
                    color: Ui.strong; font.pixelSize: Ui.fontBody; wrapMode: Text.Wrap
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Text {
                    objectName: "setupSignCommand"
                    Layout.fillWidth: true
                    text: hostSetup.signCommand
                    color: Ui.strong; font.pixelSize: Ui.fontSmall; font.family: Ui.mono
                    elide: Text.ElideMiddle; textFormat: Text.PlainText
                }
                CopyButton { text: hostSetup.signCommand }
                PrimaryButton {
                    objectName: "setupSignHere"
                    visible: hostSetup.canSignHere
                    quiet: true
                    enabled: !hostSetup.signing && hostSetup.signPeer !== ""
                    text: hostSetup.signing ? qsTr("Signing…") : qsTr("Sign from this computer")
                    onClicked: hostSetup.signHere()
                }
            }
            // which device that is, by this computer's own Tailscale (not by what the other one said)
            Text {
                objectName: "setupSignPeer"
                visible: hostSetup.canSignHere
                Layout.fillWidth: true
                text: hostSetup.signPeer !== ""
                      ? qsTr("This computer sees it waiting as %1. Sign it only if that's %2.").arg(hostSetup.signPeer).arg(sp.target)
                      : qsTr("Waiting until this computer sees it on the tailnet…")
                color: Ui.muted; font.pixelSize: Ui.fontSmall; wrapMode: Text.Wrap; textFormat: Text.PlainText
            }
            Text {
                visible: hostSetup.signError !== ""
                Layout.fillWidth: true
                text: hostSetup.signError
                color: Ui.bad; font.pixelSize: Ui.fontSmall; wrapMode: Text.Wrap; textFormat: Text.PlainText
            }
        }
    }
    Rectangle {
        Layout.fillWidth: true
        visible: sp.state === "failed"
        implicitHeight: errCol.implicitHeight + 24
        radius: Ui.cardCorner
        color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.08)
        border.color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.45)
        ColumnLayout {
            id: errCol
            x: 14; y: 12
            width: parent.width - 28
            spacing: 10
            Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: hostSetup.error; color: Ui.strong; font.pixelSize: Ui.fontBody; wrapMode: Text.Wrap }
            Text { // a chosen file that isn't the one the app pins
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: swbctl.state === "failed" && swbctl.error !== hostSetup.error
                text: swbctl.error
                color: Ui.bad; font.pixelSize: Ui.fontBody; wrapMode: Text.Wrap
            }
            RowLayout {
                spacing: 8
                PrimaryButton { text: qsTr("Try again"); onClicked: hostSetup.retry() }
                PrimaryButton { // Switchboard's tools couldn't be downloaded: a copy fetched by hand
                    objectName: "setupChooseTools"
                    visible: swbctl.canChoose
                    quiet: true
                    icon: "file"
                    text: qsTr("Choose a file…")
                    onClicked: toolsPicker.open()
                }
                PrimaryButton { quiet: true; text: qsTr("Back"); onClicked: sp.back() }
            }
        }
    }
    FileDialog {
        id: toolsPicker
        title: qsTr("The swbctl file for this computer (swbctl-linux-…)")
        fileMode: FileDialog.OpenFile
        onAccepted: swbctl.chooseFile(selectedFile)
    }
    Connections {
        target: hostSetup
        function onFinished() { celebrate.start() }
    }
}
