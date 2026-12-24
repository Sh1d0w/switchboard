import QtQuick
import QtQuick.Layouts
import Switchboard

// What the user can do about something on a machine: the server's root command that fixes it on
// that computer, to copy, and the how-to page's part about it. Fed by a capability's cause (a
// machine that can't run a kind: then Check again) or by one of its Docker's notices
// (switchboard-core: docs/site/reference/client-contract.md, "Chat resources" Capability and
// Machines `docker.notices`: `command`, `docs`). Shows nothing without either.
//   FixHelp { cap: Res.dockerCap(machine.capability) }
//   FixHelp { command: notice.command || ""; docs: notice.docs || ""; checkAgain: false }
// folded: only a Fix button until it's pressed, so an error stays one line.
ColumnLayout {
    id: help
    property var cap: null       // a kind's capability: {tier, reason?, fix?, docs?, command?}
    property string command: cap && cap.tier === "none" ? (cap.command || "") : ""
    property string docs: cap && cap.tier === "none" ? (cap.docs || "") : ""
    property bool checkAgain: true // a Check again goes with it (a cause's; a notice's is read again by itself)
    property bool folded: false
    property bool opened: false
    readonly property bool steps: !folded || opened
    visible: command !== "" || docs !== ""
    spacing: 6

    PrimaryButton {
        objectName: "fixOpen"
        visible: help.folded
        quiet: true
        flat: help.opened
        implicitHeight: 26
        icon: "wrench"
        trailingIcon: help.opened ? "chevron-up" : "chevron-down"
        text: qsTr("Fix")
        onClicked: help.opened = !help.opened
    }
    Text {
        visible: help.steps && help.command !== ""
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        // (its name is the row's title: "This machine" reads badly in a sentence)
        text: help.checkAgain ? qsTr("Run this on that machine, then Check again:") : qsTr("Run this on that machine:")
        color: Ui.secondary
        font.pixelSize: Ui.fontSmall
    }
    Rectangle {
        objectName: "fixCommandRow"
        visible: help.steps && help.command !== ""
        Layout.fillWidth: true
        implicitHeight: cmdRow.implicitHeight + 10
        radius: Math.min(Ui.radius, Ui.cardRadiusFor(height))
        color: Ui.bg
        border.color: Ui.line
        RowLayout {
            id: cmdRow
            x: 10; y: 5
            width: parent.width - 14
            spacing: 6
            Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 2; name: "terminal"; size: 13; color: Ui.muted }
            Text {
                objectName: "fixCommand"
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
                text: help.command
                color: Ui.text
                font.pixelSize: Ui.fontSmall
                font.family: Ui.mono
            }
            CopyButton { objectName: "fixCopy"; Layout.alignment: Qt.AlignTop; text: help.command; word: qsTr("Copy command") }
        }
    }
    PrimaryButton {
        objectName: "fixDocs"
        visible: help.steps && help.docs !== ""
        quiet: true
        implicitHeight: 26
        icon: "book-open"
        trailingIcon: "external-link"
        text: qsTr("How to fix")
        onClicked: backend.openLink(help.docs)
    }
}
