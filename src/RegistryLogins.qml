import QtQuick
import QtQuick.Layouts
import Switchboard

// Project settings → Environment → Registry logins (switchboard-core:
// docs/site/reference/client-contract.md, "Registry logins"; docs/site/how-to/docker-for-agents.md,
// "Registry logins"): the logins the machines' image cache uses to pull the project's private
// images. A server without them sends no `registry_logins` with the project: nothing shows.
// Each one is stored at once (PUT/DELETE /projects/{id}/registry-logins/{host}) and the project is
// read again (no event says so); a password never comes back, so the field starts empty, and what
// is typed goes when the dialog closes, opens again or shows another project. An answer that comes
// after that says nothing in the form it finds. Under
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
    // [{host, username}]: a new list only when it differs (every project event brings the same
    // ones again, and rows made anew would drop a Remove that waits for its second click)
    property var logins: []
    function sync() {
        const now = listed !== undefined && listed !== null ? Array.from(listed) : []
        const same = now.length === logins.length && now.every((l, i) => l.host === logins[i].host && l.username === logins[i].username)
        if (!same) logins = now
    }
    onListedChanged: sync()
    Component.onCompleted: sync()
    readonly property string docs: "https://github.com/Sh1d0w/switchboard-core/blob/main/docs/site/how-to/docker-for-agents.md#registry-logins"
    property int form: 0      // which showing of the form this is: an answer to an earlier one isn't its
    property int sending: -1  // the form whose add is on its way
    readonly property bool busy: sending === form // (an earlier form's add doesn't hold this one)
    property int reading: 0   // the latest read of the machines: an earlier one's answer is dropped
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

    // what is sent as the password: all of it but the line break a paste ends with (as swbctl's
    // --password-stdin does: switchboard-core: internal/cli/secret.go, readAll); the server keeps
    // it as it comes, and a token with a line break after it is refused by its registry
    function secret() { return regPassword.text.replace(/\r?\n$/, "") }
    readonly property bool ready: regHost.text.trim() !== "" && regUser.text.trim() !== "" && secret() !== ""
    function clear() {
        regHost.text = ""
        regUser.text = ""
        regPassword.text = ""
    }
    // nothing typed stays behind (the dialog opens again, or closes), and what is still on its
    // way answers to no one
    function reset() {
        ++form
        clear()
    }
    // an answer in the form that asked: its error is shown there ("" takes an earlier one away).
    // The form has gone (closed, opened again, another project): an error is a toast, so a
    // refusal is never lost. Says whether the project that asked is still the open one.
    function answered(p, f, e) {
        if (f === form) failed(e || "")
        else if (e) backend.toast(e)
        return p === pid
    }
    function add() {
        const host = regHost.text.trim()
        if (busy || !ready) return
        const p = pid, f = form
        sending = f
        backend.requestConfirmed("PUT", "/projects/" + p + "/registry-logins/" + encodeURIComponent(host),
                        { username: regUser.text.trim(), password: secret() }, qsTr("Set this registry login"), (e) => {
            if (rl.sending === f) rl.sending = -1
            if (!rl.answered(p, f, e) || e) return // (kept as typed, to correct)
            if (f === rl.form) rl.clear() // (typed since it was opened again: kept)
            backend.reloadProject()
        })
    }
    function remove(host) {
        const p = pid, f = form
        backend.requestConfirmed("DELETE", "/projects/" + p + "/registry-logins/" + encodeURIComponent(host), null, qsTr("Remove this registry login"), (e) => {
            if (rl.answered(p, f, e)) backend.reloadProject()
        })
    }
    function load() {
        const p = pid
        if (p === "") return
        const n = ++reading
        backend.request("GET", "/projects/" + p + "/resources", null, (e, r) => {
            if (n !== rl.reading || p !== rl.pid) return
            rl.machines = e || !r ? [] : (r.machines || []) // (no line rather than a wrong one)
        })
    }
    onWantChanged: if (want) load()
    onPidChanged: { ++reading; machines = []; reset(); if (want) load() }
    Timer { id: again; interval: 300; onTriggered: if (rl.want) rl.load() }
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
            color: Ui.secondary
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
                tabMoves: true // (a tab is no part of a password: Tab goes on to the next field)
                placeholder: qsTr("Password or token (paste a service account's JSON key whole)")
            }
            PrimaryButton {
                objectName: "registryAdd"
                Layout.alignment: Qt.AlignRight
                text: qsTr("Add"); quiet: true
                icon: "plus"
                busy: rl.busy
                enabled: !rl.busy && rl.ready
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
        color: Ui.secondary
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
