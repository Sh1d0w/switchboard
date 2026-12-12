import QtQuick
import QtQuick.Layouts
import Switchboard

// A machine without KVM: its agents' Docker without a VM, the owner's choice (the compose tier,
// switchboard-core: docs/site/reference/client-contract.md, "Docker without a VM"). Shown where
// the machine's capability offers it (`offer` "compose") or it's on (so it can be turned off);
// a server without `docker_no_vm` shows nothing. PATCH /machines/{id} {docker_no_vm}; the
// capability follows in the machines' next reading.
//   NoVmSwitch { machineId: machine.id }
ColumnLayout {
    id: nv
    property string machineId: ""
    readonly property var rec: (backend.machines, backend.machines.find(m => m.id === machineId) || null)
    readonly property var cap: Res.dockerCap(rec ? rec.capability : null)
    readonly property bool on: !!(rec && rec.docker_no_vm)
    readonly property bool known: !!rec && rec.docker_no_vm !== undefined && rec.docker_no_vm !== null
    property bool busy: false
    readonly property string docs: cap.docs || "https://github.com/Sh1d0w/switchboard-core/blob/main/docs/site/how-to/docker-for-agents.md#docker-without-a-vm"
    visible: known && (on || cap.offer === "compose")
    spacing: 4

    function set(v) {
        busy = true
        backend.request("PATCH", "/machines/" + encodeURIComponent(machineId), { docker_no_vm: v }, (e) => {
            nv.busy = false
            if (e) backend.toast(e)
            backend.loadMachines()
        })
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 12
        Text {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: qsTr("Docker without a VM (weaker isolation)")
            color: Ui.strong
            font.pixelSize: Ui.fontSmall + 1
            font.weight: Font.Medium
        }
        MiniSwitch {
            objectName: "noVmSwitch"
            Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
            checked: nv.on
            enabled: !nv.busy
            label: qsTr("Docker without a VM (weaker isolation)")
            onToggled: (v) => nv.set(v)
        }
    }
    Text {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: qsTr("Each chat's Docker runs as a rootless engine on this machine's own kernel, without a VM: a container can't get root here, but a kernel bug would reach the machine, and containers' own memory limits aren't applied.")
        color: Ui.muted
        font.pixelSize: Ui.fontSmall
    }
    PrimaryButton {
        objectName: "noVmLearn"
        quiet: true
        implicitHeight: 26
        icon: "book-open"
        trailingIcon: "external-link"
        text: qsTr("Learn more")
        onClicked: backend.openLink(nv.docs)
    }
}
