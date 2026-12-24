import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Settings → Models → OpenRouter: connect an account in the browser (or paste a key),
// choose models, use them. Each step advances by itself as it's done.
ColumnLayout {
    id: orc
    spacing: 12
    signal chooseModels(string providerId)

    // the account (the latest, if there are several)
    readonly property var provider: {
        const ps = backend.providers.filter(p => p.kind === "openrouter")
        return ps.length ? ps[ps.length - 1] : null
    }
    readonly property int chosen: provider ? backend.models.filter(m => m.provider_id === provider.id).length : 0
    readonly property string step: backend.openRouterStep
    property string err: ""
    property bool pasting: false
    property bool busy: false
    property var account: null

    function loadAccount() {
        account = null
        if (!provider) return
        backend.request("GET", "/providers/" + provider.id + "/account", null, (e, r) => orc.account = e ? null : r)
    }
    onProviderChanged: loadAccount()
    Component.onCompleted: loadAccount()

    function connectAccount(reconnect) {
        err = ""
        backend.connectOpenRouter(reconnect && provider ? provider.id : "", freeName("OpenRouter"), (e, r) => {
            if (e && e !== "cancelled") { orc.err = e; return }
            if (e) return
            if (r && r.warning) orc.err = r.warning
            orc.pasting = false
            orc.loadAccount()
            // straight on to choosing models when there are none yet
            if (r && r.provider && (!r.models || r.models.length === 0)) orc.chooseModels(r.provider.id)
        })
    }
    // the manual way: a pasted key (a replacement once there is an account)
    function saveKey(key) {
        busy = true
        err = ""
        const done = (e, r) => {
            orc.busy = false
            if (e) { orc.err = e; return }
            keyField.text = ""
            orc.pasting = false
            backend.refresh()
            orc.loadAccount()
            const id = r && r.provider ? r.provider.id : ""
            if (id && (!r.models || r.models.length === 0)) orc.chooseModels(id)
        }
        if (provider)
            backend.requestConfirmed("PATCH", "/providers/" + provider.id, { api_key: key }, qsTr("Connect OpenRouter"), done)
        else
            backend.requestConfirmed("POST", "/providers", { name: freeName("OpenRouter"), kind: "openrouter", api_key: key }, qsTr("Connect OpenRouter"), done)
    }
    // provider names are unique: a new account takes "OpenRouter", else "OpenRouter 2", …
    function freeName(base) {
        const taken = backend.providers.map(p => (p.name || "").trim().toLowerCase())
        for (let n = 1; ; n++) {
            const name = n === 1 ? base : base + " " + n
            if (taken.indexOf(name.toLowerCase()) < 0) return name
        }
    }
    function money(v) { return "$" + Number(v || 0).toLocaleString(Qt.locale(), 'f', 2) }

    // ---- header ----
    RowLayout {
        Layout.fillWidth: true
        spacing: 12
        Rectangle {
            implicitWidth: 40; implicitHeight: 40; radius: 11
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Qt.darker(Ui.accent, 1.25) }
                GradientStop { position: 1; color: Ui.accent }
            }
            Icon { anchors.centerIn: parent; name: "route"; size: 20; color: Ui.accentText }
        }
        Column {
            Layout.fillWidth: true
            spacing: 2
            Text { textFormat: Text.PlainText; text: qsTr("OpenRouter"); color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold }
            Text {
                textFormat: Text.PlainText
                width: parent.width
                wrapMode: Text.Wrap
                text: qsTr("One account for hundreds of models from many vendors. You pay OpenRouter; Usage shows what every request cost.")
                color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1
            }
        }
    }
    Rectangle { // where the key lives
        Layout.fillWidth: true
        implicitHeight: trust.implicitHeight + 18
        radius: Math.max(Ui.radius, 10)
        color: Qt.rgba(Ui.ok.r, Ui.ok.g, Ui.ok.b, 0.08)
        border.color: Qt.rgba(Ui.ok.r, Ui.ok.g, Ui.ok.b, 0.3)
        RowLayout {
            id: trust
            x: 12; y: 9
            width: parent.width - 24
            spacing: 10
            Icon { name: "shield-check"; size: 16; color: Ui.ok }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("The key is kept on the Switchboard server with your other keys. Agents never see it: their requests reach OpenRouter only through Switchboard.")
                color: Ui.text; font.pixelSize: Ui.fontSmall + 1
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 0
        StepItem {
            Layout.fillWidth: true
            number: 1
            title: qsTr("Connect your account")
            // where the key goes, and what OpenRouter says about it (its label may be absent)
            summary: {
                if (!orc.provider)
                    return ""
                const a = orc.account, parts = [qsTr("Connected to %1").arg(orc.provider.base_url)]
                if (a && a.label)
                    parts.push(qsTr("key “%1”").arg(a.label))
                if (a)
                    parts.push(a.limit !== null && a.limit !== undefined ? qsTr("%1 used of %2").arg(orc.money(a.usage)).arg(orc.money(a.limit))
                                                                          : qsTr("%1 used").arg(orc.money(a.usage)))
                return parts.join(" · ")
            }
            // open again while reconnecting or replacing the key
            state_: orc.provider && orc.step === "" && !orc.pasting ? 2 : 1
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                lineHeight: 1.2
                color: Ui.text; font.pixelSize: Ui.fontSmall + 1
                text: qsTr("Your browser opens OpenRouter. Sign in and approve, and OpenRouter makes a key for Switchboard (you can give it a credit limit there). Then come back here.")
            }
            // waiting for the browser
            Rectangle {
                Layout.fillWidth: true
                visible: orc.step !== ""
                implicitHeight: visible ? wait.implicitHeight + 20 : 0
                radius: Math.max(Ui.radius, 10)
                color: Ui.accentSoft
                border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.4)
                opacity: visible ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                RowLayout {
                    id: wait
                    x: 12; y: 10
                    width: parent.width - 24
                    spacing: 10
                    Spinner { size: 16; running: orc.step !== "" }
                    Column {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            textFormat: Text.PlainText
                            text: orc.step === "finishing" ? qsTr("Connecting your account…")
                                : orc.step === "starting" ? qsTr("Opening OpenRouter…") : qsTr("Waiting for you in the browser…")
                            color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                        }
                        Text {
                            textFormat: Text.PlainText
                            width: parent.width
                            wrapMode: Text.Wrap
                            visible: orc.step === "browser"
                            text: qsTr("Approve Switchboard on openrouter.ai. This page carries on by itself when you do.")
                            color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1
                        }
                    }
                    PrimaryButton { visible: orc.step === "browser"; text: qsTr("Cancel"); quiet: true; onClicked: backend.cancelOpenRouter() }
                }
            }
            RowLayout {
                visible: orc.step === ""
                spacing: 8
                PrimaryButton {
                    text: orc.provider ? qsTr("Reconnect") : qsTr("Connect with OpenRouter")
                    icon: "log-in"
                    trailingIcon: "external-link"
                    quiet: !!orc.provider
                    onClicked: orc.connectAccount(!!orc.provider)
                }
                PrimaryButton {
                    text: orc.pasting ? qsTr("Hide") : qsTr("Paste a key instead")
                    icon: "key-round"
                    quiet: true
                    flat: true
                    onClicked: orc.pasting = !orc.pasting
                }
            }
            RowLayout { // the manual way
                visible: orc.pasting && orc.step === ""
                Layout.fillWidth: true
                spacing: 8
                Field {
                    id: keyField
                    Layout.fillWidth: true
                    placeholderText: qsTr("OpenRouter API key (sk-or-…)")
                    echoMode: TextInput.Password
                    onAccepted: if (text.trim() !== "") saveKey.clicked()
                }
                PrimaryButton {
                    id: saveKey
                    text: orc.provider ? qsTr("Replace key") : qsTr("Add")
                    busy: orc.busy
                    enabled: keyField.text.trim() !== "" && !orc.busy
                    onClicked: orc.saveKey(keyField.text.trim())
                }
                PrimaryButton { text: qsTr("Get a key"); quiet: true; trailingIcon: "external-link"; onClicked: backend.openLink("https://openrouter.ai/settings/keys") }
            }
        }
        StepItem {
            Layout.fillWidth: true
            number: 2
            title: qsTr("Choose models")
            summary: qsTr("%n models chosen.", "", orc.chosen)
            state_: !orc.provider ? 0 : orc.chosen > 0 ? 2 : 1
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                lineHeight: 1.2
                color: Ui.text; font.pixelSize: Ui.fontSmall + 1
                text: qsTr("Search the catalog and tick the models you want. Only models that call tools can run agents; the others are shown with the reason.")
            }
            PrimaryButton { text: qsTr("Choose models"); icon: "list-checks"; onClicked: orc.chooseModels(orc.provider.id) }
        }
        StepItem {
            Layout.fillWidth: true
            number: 3
            last: true
            title: qsTr("Use them")
            state_: orc.provider && orc.chosen > 0 ? 1 : 0
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                lineHeight: 1.2
                color: Ui.text; font.pixelSize: Ui.fontSmall + 1
                text: qsTr("Pick one for a chat (its model chip) or as a project's default. Chats can give the agents they start any of them by name: ask for “a reviewer on Opus 5.5”.")
            }
            RowLayout {
                spacing: 8
                PrimaryButton { text: qsTr("Change models"); icon: "list-checks"; quiet: true; onClicked: orc.chooseModels(orc.provider.id) }
                PrimaryButton { text: qsTr("Reconnect"); icon: "log-in"; quiet: true; flat: true; onClicked: orc.connectAccount(true) }
                PrimaryButton { text: qsTr("Replace key"); icon: "key-round"; quiet: true; flat: true; onClicked: { orc.err = ""; orc.pasting = true } }
            }
        }
    }
    Text { textFormat: Text.PlainText; visible: orc.err !== ""; text: orc.err; color: Ui.bad; font.pixelSize: Ui.fontSmall; Layout.fillWidth: true; wrapMode: Text.Wrap }
}
