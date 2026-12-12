import QtQuick
import QtQuick.Layouts
import Switchboard

// What the user can do about a machine that can't run a kind (its capability's cause): the
// server's root command that fixes it on that computer, to copy, then Check again, and the
// how-to page's part about it (switchboard-core: docs/site/reference/client-contract.md, "Chat
// resources", Capability: `command` for fix kvm/packages, `docs`). Shows nothing without either.
//   FixHelp { cap: Res.dockerCap(machine.capability); machine: "gmktec" }
ColumnLayout {
    id: help
    property var cap: ({})       // a kind's capability: {tier, reason?, fix?, docs?, command?}
    property string machine: ""  // its name, for the hint
    readonly property string command: cap && cap.tier === "none" ? (cap.command || "") : ""
    readonly property string docs: cap && cap.tier === "none" ? (cap.docs || "") : ""
    visible: command !== "" || docs !== ""
    spacing: 6

    Text {
        visible: help.command !== ""
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: help.machine !== "" ? qsTr("Run this on %1, then Check again:").arg(help.machine) : qsTr("Run this on the machine, then Check again:")
        color: Ui.muted
        font.pixelSize: Ui.fontSmall
    }
    Rectangle {
        visible: help.command !== ""
        Layout.fillWidth: true
        implicitHeight: cmdRow.implicitHeight + 10
        radius: Ui.radius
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
        visible: help.docs !== ""
        quiet: true
        implicitHeight: 26
        icon: "book-open"
        trailingIcon: "external-link"
        text: qsTr("How to fix")
        onClicked: backend.openLink(help.docs)
    }
}
