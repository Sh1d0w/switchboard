import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Settings → Operator: the server's own assistant (switchboard-core: docs/site/reference/operator.md,
// "Settings"). On or off, the model it runs on (only one that passed the tool-call test; a model
// elsewhere than on this network is said plainly), its daily token cap, what it may propose
// and what stays the user's, and clearing every conversation.
ColumnLayout {
    id: pane
    spacing: 28
    readonly property var s: backend.operatorSettings
    readonly property bool loaded: s.enabled !== undefined
    readonly property var usable: Ui.operatorModels
    readonly property bool global: backend.operatorGlobal
    // what the model's provider is, and where ("Anthropic · api.anthropic.com")
    function providerOf(modelId) {
        const m = backend.models.find(x => x.id === modelId)
        const p = m ? backend.providers.find(x => x.id === m.provider_id) : null
        if (!p)
            return ""
        const hosts = { anthropic: "api.anthropic.com", openai: "api.openai.com", google: "generativelanguage.googleapis.com", openrouter: "openrouter.ai" }
        // (the address's host: after the scheme, before a path; no user part)
        const addr = /^[a-z][a-z0-9+.-]*:\/\/(?:[^@\/?#]*@)?([^\/?#]+)/i.exec(p.base_url || "")
        const host = (addr ? addr[1] : "") || hosts[p.kind] || ""
        return host ? qsTr("%1 · %2").arg(p.name || p.kind).arg(host) : (p.name || p.kind || "")
    }
    // the change kinds it may propose, in words (a kind this app doesn't know: its own name)
    readonly property var kindNames: ({
        set_model_label: qsTr("A model's display name"),
        set_model_prices: qsTr("A model's prices"),
        set_model_context: qsTr("A model's context size"),
        set_project_models: qsTr("A project's models"),
        set_project_effort: qsTr("A project's default effort"),
        set_project_advisor: qsTr("A project's advisor model"),
        set_project_stage: qsTr("A project's stage agents"),
        set_project_resources: qsTr("A project's Docker and Android devices"),
        set_project_machines: qsTr("Which machines a project's agents run on"),
        tighten_project_permissions: qsTr("Tighter project permissions"),
        set_machine_limits: qsTr("A machine's limits"),
        disable_automation: qsTr("Turning an automation off"),
        set_advisor_model: qsTr("The default advisor model"),
        stop_chat: qsTr("Stopping an agent"),
        restart_chat: qsTr("Restarting an agent"),
        retry_start: qsTr("Retrying an agent's start"),
        send_message: qsTr("Sending a message to an agent"),
        start_chat: qsTr("Starting a chat"),
        answer_question: qsTr("Answering an agent's question"),
        mark_done: qsTr("Marking a chat done"),
        create_automation: qsTr("Creating an automation"),
        edit_automation: qsTr("Editing an automation, or turning it on or off"),
        run_automation: qsTr("Running an automation once"),
        edit_memory: qsTr("Editing a project's memory")
    })
    // a server that proposes messages (send_message): messaging needs a card then, and only
    // starting agents stays the user's; an older one writes drafts for both
    readonly property bool proposesMessages: proposes("send_message")
    function proposes(k) { return (s.proposable || []).indexOf(k) >= 0 }
    function tokens(n) { return Number(n || 0).toLocaleString(Qt.locale(), "f", 0) }
    function kindName(k) {
        if (kindNames[k])
            return kindNames[k]
        const words = String(k).replace(/^set_/, "").replace(/_/g, " ")
        return words.charAt(0).toUpperCase() + words.slice(1)
    }

    SettingsSection {
        title: qsTr("Operator")
        SettingsCard {
            padding: 0
            spacing: 0
            SettingRow {
                title: qsTr("Operator")
                description: qsTr("The server's own assistant: it reads agents, models, machines and settings, and proposes changes and work for you to approve.")
                hint: qsTr("It runs inside the server, not in a container, and changes nothing on its own: every change is a card you approve or deny.")
                controlWidth: 60
                MiniSwitch {
                    objectName: "operatorEnabled"
                    enabled: pane.loaded
                    checked: !!pane.s.enabled
                    onToggled: (on) => backend.setOperatorSettings({ enabled: on })
                }
            }
            SettingRow {
                title: qsTr("Model")
                description: pane.usable.length > 0 ? qsTr("Only models that passed the tool-call test can run it.")
                                                    : qsTr("No model has passed the tool-call test yet: test one in Models.")
                controlWidth: 300
                ModelSelect { // (its model stays the choice when it can't be used now: the line below says so)
                    objectName: "operatorModel"
                    Layout.preferredWidth: 240
                    enabled: pane.loaded
                    models: pane.usable
                    choices: [{ id: "", name: qsTr("None") }]
                    value: pane.s.model_id || ""
                    onPicked: (id) => { if (id !== value) backend.setOperatorSettings({ model_id: id }) }
                }
                below: [
                    Text {
                        objectName: "operatorProviderNote"
                        visible: pane.global
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        text: qsTr("This model's provider sees text from every project; a local model keeps it on your network. Claude subscription models aren't listed: they only run inside an agent's container.")
                        color: Ui.muted
                        font.pixelSize: Ui.fontBody
                    },
                    RowLayout { // what it reads leaves this network
                        objectName: "operatorRemote"
                        visible: pane.loaded && !!pane.s.model_id && pane.s.model_local === false
                        Layout.fillWidth: true
                        spacing: 6
                        Icon { name: "triangle-alert"; size: 14; color: Ui.warn; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            text: qsTr("Operator sends what it reads (masked) to %1").arg(pane.providerOf(pane.s.model_id || "") || qsTr("its provider"))
                            color: Ui.warn
                            font.pixelSize: Ui.fontBody
                        }
                    },
                    Text {
                        visible: pane.loaded && !!pane.s.model_id && pane.s.model_ok === false
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        text: qsTr("This model can't run Operator now: it is off, gone, or hasn't passed the tool-call test.")
                        color: Ui.bad
                        font.pixelSize: Ui.fontBody
                    }
                ]
            }
            SettingRow {
                visible: pane.global
                title: qsTr("Effort")
                description: (pane.s.efforts || []).length > 0 ? qsTr("How much the model reasons before each step.") : qsTr("This model has no effort levels to choose from.")
                controlWidth: 220
                Select {
                    objectName: "operatorEffort"
                    Layout.preferredWidth: 160
                    readonly property var keys: [""].concat(pane.s.efforts || [])
                    enabled: pane.loaded && keys.length > 1
                    Accessible.name: qsTr("Operator's effort")
                    meterKeys: keys
                    model: keys.map(l => l ? Ui.effortName(l) : qsTr("Default"))
                    currentIndex: Math.max(0, keys.indexOf(pane.s.effort || ""))
                    onActivated: (i) => { if (keys[i] !== (pane.s.effort || "")) backend.setOperatorSettings({ effort: keys[i] }) }
                }
            }
            SettingRow {
                visible: pane.global
                title: qsTr("Context size")
                description: (pane.s.context_model || 0) > 0
                    ? qsTr("The most tokens a step sends; a longer conversation is summarised to fit. This model takes %1.").arg(pane.tokens(pane.s.context_model))
                    : qsTr("The most tokens a step sends; a longer conversation is summarised to fit.")
                controlWidth: 220
                Select {
                    objectName: "operatorContext"
                    Layout.preferredWidth: 160
                    // (sizes the model takes, and the one set now whatever it is)
                    readonly property var sizes: {
                        const most = pane.s.context_model || 1000000, now = pane.s.context || 0
                        const list = [32000, 64000, 100000, 200000, 500000, 1000000].filter(n => n <= most)
                        if (now > 0 && list.indexOf(now) < 0) list.push(now)
                        return [0].concat(list.sort((a, b) => a - b))
                    }
                    enabled: pane.loaded
                    Accessible.name: qsTr("Operator's context size")
                    model: sizes.map(n => n === 0 ? qsTr("Default (%1)").arg(pane.tokens(pane.s.context_default || 100000)) : pane.tokens(n))
                    currentIndex: sizes.indexOf(pane.s.context || 0)
                    onActivated: (i) => { if (sizes[i] !== (pane.s.context || 0)) backend.setOperatorSettings({ context: sizes[i] }) }
                }
            }
            SettingRow {
                title: qsTr("Daily token cap")
                description: pane.loaded ? qsTr("Tokens a day, the cache included, until the server's midnight; 0 is no cap. Used today: %1.").arg(Number(pane.s.used_today || 0).toLocaleString(Qt.locale(), "f", 0))
                                         : qsTr("Tokens a day, the cache included, until the server's midnight; 0 is no cap.")
                controlWidth: 220
                Field {
                    id: capField
                    objectName: "operatorCap"
                    Layout.preferredWidth: 130
                    enabled: pane.loaded
                    horizontalAlignment: TextInput.AlignRight
                    validator: IntValidator { bottom: 0; top: 2000000000 }
                    text: pane.loaded ? String(pane.s.daily_cap || 0) : ""
                    onAccepted: capSet.clicked()
                }
                PrimaryButton {
                    id: capSet
                    objectName: "operatorCapSet"
                    text: qsTr("Set")
                    quiet: true
                    enabled: pane.loaded && capField.acceptableInput && parseInt(capField.text) !== (pane.s.daily_cap || 0)
                    onClicked: if (enabled) backend.setOperatorSettings({ daily_cap: parseInt(capField.text) })
                }
            }
        }
    }

    SettingsSection {
        title: qsTr("What it may change")
        SettingsCard {
            spacing: 10
            RowLayout {
                Layout.fillWidth: true
                spacing: 24
                ColumnLayout { // it proposes, you approve
                    objectName: "operatorProposable"
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.alignment: Qt.AlignTop
                    spacing: 6
                    Text { textFormat: Text.PlainText; text: qsTr("It may propose"); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                    Repeater {
                        model: pane.s.proposable || []
                        delegate: RowLayout {
                            required property string modelData
                            spacing: 6
                            Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 1; name: "check"; size: 13; color: Ui.ok }
                            Text { Layout.fillWidth: true; textFormat: Text.PlainText; wrapMode: Text.Wrap; text: pane.kindName(modelData); color: Ui.text; font.pixelSize: Ui.fontBody }
                        }
                    }
                    Text {
                        visible: (pane.s.proposable || []).length === 0
                        textFormat: Text.PlainText
                        text: pane.loaded ? qsTr("Nothing: it only reads.") : qsTr("Loading…")
                        color: Ui.muted
                        font.pixelSize: Ui.fontBody
                    }
                }
                ColumnLayout { // never through Operator: it links to the place instead
                    objectName: "operatorYours"
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.alignment: Qt.AlignTop
                    spacing: 6
                    Text { textFormat: Text.PlainText; text: qsTr("Yours only"); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                    Repeater {
                        // (the plan's list: Operator links to the place instead; stop/restart/retry and
                        // tightening permissions are proposals, so they aren't here)
                        model: [qsTr("Keys, tokens and passwords"), qsTr("Connections, sign-ins and connected tools"),
                                qsTr("Env, secrets and setup scripts"), qsTr("Loosening permissions, network access"),
                                pane.proposes("edit_automation") ? "" : qsTr("Turning automations on or editing them"),
                                pane.proposes("start_chat") ? qsTr("Agents' requests for a permission")
                                    : pane.proposesMessages ? qsTr("Starting agents") : qsTr("Messaging or starting agents (it writes drafts)"),
                                qsTr("Deleting, archiving and retention"), qsTr("Updates and backups")].filter(t => t !== "")
                        delegate: RowLayout {
                            required property string modelData
                            spacing: 6
                            Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 1; name: "shield"; size: 13; color: Ui.muted }
                            Text { Layout.fillWidth: true; textFormat: Text.PlainText; wrapMode: Text.Wrap; text: modelData; color: Ui.text; font.pixelSize: Ui.fontBody }
                        }
                    }
                }
            }
        }
    }

    SettingsSection {
        title: qsTr("Conversations")
        SettingsCard {
            padding: 0
            spacing: 0
            SettingRow {
                title: qsTr("Clear all conversations")
                description: qsTr("Deletes every Operator conversation; changes still waiting are cancelled.")
                controlWidth: 200
                ConfirmButton {
                    objectName: "operatorClear"
                    text: qsTr("Clear all")
                    confirmText: qsTr("Delete them all?")
                    enabled: backend.operatorConversations.length > 0
                    onConfirmed: backend.clearOperatorConversations(null)
                }
            }
        }
    }
}
