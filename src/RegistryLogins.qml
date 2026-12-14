import QtQuick
import QtQuick.Layouts
import Switchboard

// Project settings → Environment → Registry logins (switchboard-core:
// docs/site/reference/client-contract.md, "Registry logins"; docs/site/how-to/docker-for-agents.md,
// "Registry logins"): the logins the machines' image cache uses to pull the project's private
// images. A server without them sends no `registry_logins` with the project: nothing shows.
// Each one is stored at once (PUT/DELETE /projects/{id}/registry-logins/{host}) and the project is
// read again (no event says so); a password never comes back, so the field starts empty. Under
// the logins, a line per machine the project's chats may run on whose agent is too old to use
// them (GET /projects/{id}/resources' machines: a VM tier without capability.docker.registry_logins).
//   RegistryLogins { active: page.current; onFailed: (e) => dlg.err = e }
SettingsSection {
    id: rl
    objectName: "registryLogins"
    property bool active: false // its page is open: the machines are read
    signal failed(string error) // the server's answer to an add or a remove, to show as it is
    readonly property string pid: backend.projectId
    readonly property var listed: backend.project.registry_logins
    readonly property bool supported: listed !== undefined && listed !== null
    readonly property var logins: supported ? listed : []
    readonly property string docs: "https://github.com/Sh1d0w/switchboard-core/blob/main/docs/site/how-to/docker-for-agents.md#registry-logins"
    property bool busy: false // an add on its way
    property var machines: []  // GET /projects/{id}/resources' machines
    // the machines its chats may run on whose agent can't use the logins (a VM tier only: Docker
    // without a VM is sent none, whatever it says)
    readonly property var older: logins.length === 0 ? [] : machines.filter(m => {
        const d = Res.dockerCap(m.capability)
        return d.tier === "vm" && d.registry_logins !== true
    })
    readonly property bool want: active && supported && logins.length > 0
    visible: supported
    title: qsTr("Registry logins")
    description: qsTr("Logins to container registries, for this project's private images.")
    actions: AtOnce {}

    // nothing typed stays behind (the dialog opens again, or closes)
    function reset() {
        regHost.text = ""
        regUser.text = ""
        regPassword.text = ""
    }
    function add() {
        const host = regHost.text.trim()
        if (busy || host === "" || regUser.text.trim() === "" || regPassword.text === "") return
        busy = true
        const p = pid
        backend.request("PUT", "/projects/" + p + "/registry-logins/" + encodeURIComponent(host),
                        { username: regUser.text, password: regPassword.text }, (e) => {
            rl.busy = false
            rl.failed(e || "")
            if (e || p !== rl.pid) return // (kept as typed, to correct)
            rl.reset()
            backend.reloadProject()
        })
    }
    function remove(host) {
        const p = pid
        backend.request("DELETE", "/projects/" + p + "/registry-logins/" + encodeURIComponent(host), null, (e) => {
            rl.failed(e || "")
            backend.reloadProject()
        })
    }
    function load() {
        const p = pid
        if (p === "") return
        backend.request("GET", "/projects/" + p + "/resources", null, (e, r) => {
            if (p !== rl.pid || e || !r) return // (no line rather than a wrong one)
            rl.machines = r.machines || []
        })
    }
    onWantChanged: if (want) load()
    onPidChanged: { machines = []; reset(); if (want) load() }
    Timer { id: again; interval: 300; onTriggered: rl.load() }
    Connections {
        target: backend
        enabled: rl.want
        function onMachinesChanged() { again.restart() } // (a machine updated: its capability with it)
    }

    SettingsCard {
        padding: 0
        spacing: 0
        Repeater {
            model: rl.logins
            delegate: SettingsListRow {
                id: lrow
                objectName: "registryLogin"
                required property var modelData
                required property int index
                divider: index > 0
                title: modelData.host + " · " + modelData.username
                leadingWidth: 34
                leading: IconTile { icon: "key-round"; tint: Ui.accent }
                actionsWidth: 110
                actions: ConfirmButton {
                    objectName: "registryLoginRemove"
                    Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                    text: qsTr("Remove")
                    confirmText: qsTr("Click again")
                    implicitHeight: 28
                    onConfirmed: rl.remove(lrow.modelData.host)
                }
            }
        }
        Text {
            visible: rl.logins.length === 0
            Layout.fillWidth: true
            Layout.margins: 16
            Layout.bottomMargin: 4
            textFormat: Text.PlainText
            text: qsTr("No registry logins yet. Public images need none.")
            color: Ui.muted
            font.pixelSize: Ui.fontSmall + 1
            wrapMode: Text.Wrap
        }
        Rectangle { visible: rl.logins.length > 0; Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
        ColumnLayout { // add one
            Layout.fillWidth: true
            Layout.margins: 12
            Layout.leftMargin: 16
            spacing: 8
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Field { id: regHost; objectName: "registryHost"; Layout.preferredWidth: 220; placeholderText: "gcr.io"; font.family: Ui.mono }
                Field { id: regUser; objectName: "registryUser"; Layout.fillWidth: true; Layout.minimumWidth: 80; placeholderText: qsTr("Username") }
            }
            CodeArea {
                id: regPassword
                objectName: "registryPassword"
                Layout.fillWidth: true
                rows: 3
                maxHeight: 180
                wrapMode: TextEdit.WrapAnywhere // (a key is one long line or a JSON file: shown whole)
                placeholder: qsTr("Password or token (paste a service account's JSON key whole)")
            }
            PrimaryButton {
                objectName: "registryAdd"
                Layout.alignment: Qt.AlignRight
                text: qsTr("Add"); quiet: true
                icon: "plus"
                busy: rl.busy
                enabled: !rl.busy && regHost.text.trim() !== "" && regUser.text.trim() !== "" && regPassword.text !== ""
                onClicked: rl.add()
            }
        }
    }
    Repeater { // machines that can't use them yet
        model: rl.older
        delegate: RowLayout {
            required property var modelData
            objectName: "registryOlderMachine"
            Layout.fillWidth: true
            spacing: 6
            Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 2; name: "triangle-alert"; size: 13; color: Ui.warn }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: qsTr("%1 runs an older Switchboard: update this machine to cache this project's private images there.").arg(modelData.machine || modelData.machine_id)
                color: Ui.warn
                font.pixelSize: Ui.fontSmall + 1
            }
        }
    }
    Text {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: qsTr("The image cache uses these to pull this project's private images once per machine; agents never see them. Use read-only credentials: a token with read:packages (ghcr.io), a read-only access token (Docker Hub), a service account with read access and username _json_key (gcr.io, Artifact Registry).")
        color: Ui.muted
        font.pixelSize: Ui.fontSmall
        lineHeight: 1.1
    }
    PrimaryButton {
        objectName: "registryLearn"
        quiet: true
        implicitHeight: 26
        icon: "book-open"
        trailingIcon: "external-link"
        text: qsTr("Learn more")
        onClicked: backend.openLink(rl.docs)
    }
}
