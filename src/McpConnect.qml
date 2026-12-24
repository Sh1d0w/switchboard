import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Settings → Connections → Add a tool server (and Sign in again): a catalog service or any
// MCP server address; signing in in the browser (the scopes it will ask for are shown
// first) or with a key. From Settings it's a global server, on for every project or not
// (everywhere); from a project's settings (projectId) it's that project's own. The browser comes back to a listener on this computer, port 33418
// (another when it's taken); or the user pastes the address it ended on.
ModalFrame {
    id: dlg
    title: serverId !== "" && signingOnly ? qsTr("Sign in to %1").arg(name.text)
         : projectId !== "" ? qsTr("Add a tool server for this project") : qsTr("Add a tool server")
    form: true
    holdOpen: busy || step !== "" || preset !== ""
    initialFocus: signingOnly ? null : name
    gap: 14

    property string projectId: ""      // a project's own server ("": a global one)
    property bool everywhere: true     // a global one: on for every project once added

    property var catalog: []
    property int callbackPort: 33418
    property string preset: ""         // a catalog id, or "" (Other)
    property string auth: "oauth"      // oauth | header | none
    property string scheme: "bearer"
    property string serverId: ""       // made already (a sign-in under way or retried)
    property bool signingOnly: false   // Sign in again: no form
    property bool busy: false
    property string err: ""
    property bool needClient: false    // the service offers no registration: a client ID is needed
    property var scopes: []
    property bool showAllScopes: false
    property bool pasting: false
    readonly property string step: backend.mcpStep
    readonly property var presetInfo: catalog.find(p => p.id === preset) || null
    readonly property var authChoices: presetInfo ? presetInfo.auth : ["oauth", "header", "none"]

    function load() {
        backend.request("GET", "/mcp/catalog", null, (e, r) => {
            if (!e && r) { dlg.catalog = r.presets || []; dlg.callbackPort = r.callback_port || 33418 }
        })
    }
    function reset() {
        err = ""; busy = false; needClient = false; scopes = []; showAllScopes = false; pasting = false
        serverId = ""; signingOnly = false; projectId = ""; everywhere = true
        name.text = ""; address.text = ""; clientId.text = ""; clientSecret.text = ""; keyField.text = ""; headerName.text = "Authorization"
    }
    // a new server: global, or a project's own (pid)
    function openNew(pid) {
        reset()
        projectId = pid || ""
        load()
        pick("")
        open()
    }
    // sign in again to one that exists
    function openSignIn(server) {
        reset()
        load()
        serverId = server.id
        signingOnly = true
        name.text = server.name
        address.text = server.url
        auth = "oauth"
        open()
        startSignIn()
    }
    function pick(id) {
        preset = id
        err = ""
        needClient = false
        const p = catalog.find(x => x.id === id)
        if (p) {
            name.text = p.name
            address.text = p.url
            auth = p.auth[0]
            scheme = p.scheme || "bearer"
            headerName.text = p.header || "Authorization"
        } else {
            name.text = ""
            address.text = ""
            auth = "oauth"
        }
    }
    onClosed: if (step !== "") backend.cancelMcp()

    function create(done) {
        const body = { name: name.text.trim(), url: address.text.trim(), preset: preset, auth: auth,
                       scope: projectId !== "" ? "project:" + projectId : "global", global_on: projectId === "" && everywhere }
        if (auth === "header")
            body.header = { name: headerName.text.trim(), scheme: scheme, value: keyField.text }
        if (auth === "oauth" && clientId.text.trim() !== "")
            body.client = { id: clientId.text.trim(), secret: clientSecret.text }
        busy = true
        err = ""
        backend.requestConfirmed("POST", "/mcp/servers", body, qsTr("Add an MCP server"), (e, r) => {
            dlg.busy = false
            if (e === "cancelled") return // (given up: the form stays, as it was)
            if (e) { dlg.err = e; return }
            keyField.text = ""
            clientSecret.text = ""
            dlg.serverId = r.id
            backend.loadMcpServers()
            done(r)
        })
    }
    function submit() {
        if (serverId !== "" && auth === "oauth") { // made already: the client id changed, or sign in again
            if (clientId.text.trim() !== "") {
                busy = true
                backend.requestConfirmed("PATCH", "/mcp/servers/" + serverId, { client: { id: clientId.text.trim(), secret: clientSecret.text } }, qsTr("Change this MCP server"), (e) => {
                    dlg.busy = false
                    if (e === "cancelled") return // (given up: the form stays, as it was)
                    if (e) { dlg.err = e; return }
                    clientSecret.text = ""
                    dlg.startSignIn()
                })
            } else startSignIn()
            return
        }
        create((r) => {
            if (dlg.auth === "oauth") dlg.startSignIn()
            else dlg.close()
        })
    }
    function startSignIn() {
        err = ""
        scopes = []
        pasting = false
        backend.connectMcp(serverId, (e, st) => {
            if (e) return // (done hears it too)
            dlg.scopes = st.scopes || []
        }, (e, srv) => {
            if (e === "cancelled") return
            if (e) {
                dlg.err = e
                dlg.needClient = e.indexOf("client ID") >= 0
                return
            }
            backend.loadMcpServers()
            dlg.close()
        })
    }

    Text {
        visible: !dlg.signingOnly
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: dlg.projectId !== "" ? qsTr("An outside service only this project's agents can use, such as its own Jira or Sentry. The sign-in stays on the Switchboard machine.")
                                   : qsTr("An outside service agents can use, such as Jira or Linear. The sign-in stays on the Switchboard machine.")
        color: Ui.secondary; font.pixelSize: Ui.fontBody
    }

    // ---- presets ----
    Flow {
        visible: !dlg.signingOnly
        Layout.fillWidth: true
        spacing: 8
        Repeater {
            model: dlg.catalog.concat([{ id: "", name: qsTr("Other") }])
            delegate: Rectangle {
                required property var modelData
                readonly property bool sel: dlg.preset === modelData.id
                implicitWidth: pl.implicitWidth + 28
                implicitHeight: 32
                radius: 16
                color: sel ? Ui.accentSoft : ph.hovered ? Ui.surface : "transparent"
                border.color: sel ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.7) : Ui.line
                Behavior on color { ColorAnimation { duration: Ui.fast } }
                Behavior on border.color { ColorAnimation { duration: Ui.fast } }
                Row {
                    id: pl
                    anchors.centerIn: parent
                    spacing: 6
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: modelData.id === "" ? "plus" : "plug"; size: 13; color: sel ? Ui.accent : Ui.muted }
                    Text { anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText; text: modelData.name; color: sel ? Ui.strong : Ui.text; font.pixelSize: Ui.fontSmall + 1 }
                }
                HoverHandler { id: ph; cursorShape: Qt.PointingHandCursor }
                TapHandler { enabled: dlg.serverId === ""; onTapped: dlg.pick(modelData.id) }
                KeyPress { inset: false; corner: 16; enabled: dlg.serverId === ""; onPressed: dlg.pick(modelData.id) }
            }
        }
    }
    Text {
        visible: !dlg.signingOnly && !!dlg.presetInfo && !!dlg.presetInfo.notes
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: dlg.presetInfo ? (dlg.presetInfo.notes || "") : ""
        color: Ui.secondary; font.pixelSize: Ui.fontBody
    }

    // ---- the form: one column of names, one of fields ----
    component RowName: Text {
        Layout.preferredWidth: 96
        textFormat: Text.PlainText
        color: Ui.secondary
        font.pixelSize: Ui.fontBody
    }
    GridLayout {
        id: grid
        visible: !dlg.signingOnly || dlg.needClient
        Layout.fillWidth: true
        columns: 2
        columnSpacing: 12
        rowSpacing: 10
        readonly property bool oauth: dlg.auth === "oauth"
        readonly property bool key: dlg.auth === "header" && !dlg.signingOnly
        RowName { visible: !dlg.signingOnly; text: qsTr("Name") }
        Field { id: name; visible: !dlg.signingOnly; Layout.fillWidth: true; placeholderText: qsTr("Jira"); maximumLength: 40; enabled: dlg.serverId === "" }
        RowName { visible: !dlg.signingOnly; text: qsTr("Address") }
        Field { id: address; visible: !dlg.signingOnly; Layout.fillWidth: true; placeholderText: "https://mcp.example.com/mcp"; enabled: dlg.serverId === "" }
        // the endpoints of a service whose own documents disagree
        Item { visible: alternatives.visible }
        ColumnLayout {
            id: alternatives
            visible: !dlg.signingOnly && !!dlg.presetInfo && !!dlg.presetInfo.alternatives && dlg.serverId === ""
            Layout.fillWidth: true
            spacing: 4
            Repeater {
                model: dlg.presetInfo && dlg.presetInfo.alternatives ? dlg.presetInfo.alternatives : []
                delegate: Rectangle {
                    required property var modelData
                    readonly property bool sel: address.text === modelData.url
                    Layout.fillWidth: true
                    implicitHeight: 40
                    radius: Math.min(Ui.radius, Ui.cardRadiusFor(height))
                    color: sel ? Ui.accentSoft : ah.hovered ? Ui.surface : "transparent"
                    border.color: sel ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.5) : Ui.line
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10; anchors.rightMargin: 10
                        spacing: 8
                        Icon { name: sel ? "circle-check" : "circle"; size: 14; color: sel ? Ui.accent : Ui.muted }
                        Text { textFormat: Text.PlainText; text: modelData.url; color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono }
                        Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: modelData.note; color: Ui.secondary; font.pixelSize: Ui.fontSmall; elide: Text.ElideRight }
                    }
                    HoverHandler { id: ah; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: address.text = modelData.url }
                    KeyPress { onPressed: address.text = modelData.url }
                }
            }
        }
        RowName { visible: !dlg.signingOnly; text: qsTr("Sign in") }
        Segmented {
            visible: !dlg.signingOnly
            Layout.fillWidth: true
            enabled: dlg.serverId === ""
            options: [{ key: "oauth", label: qsTr("In the browser") }, { key: "header", label: qsTr("With a key or token") }, { key: "none", label: qsTr("None") }]
                .filter(o => dlg.authChoices.indexOf(o.key) >= 0)
            current: dlg.auth
            onPicked: (k) => { dlg.auth = k; dlg.err = "" }
        }
        // in the browser: an optional client ID, and the address to register it with
        RowName { visible: grid.oauth; text: qsTr("Client ID") }
        RowLayout {
            visible: grid.oauth
            Layout.fillWidth: true
            spacing: 8
            Field {
                id: clientId
                Layout.fillWidth: true
                placeholderText: dlg.needClient ? qsTr("This service needs one") : qsTr("Only if the service asks for one")
            }
            Field {
                id: clientSecret
                Layout.preferredWidth: 180
                visible: clientId.text.trim() !== ""
                placeholderText: qsTr("Secret (if any)")
                echoMode: TextInput.Password
            }
        }
        RowName { visible: grid.oauth; text: qsTr("Callback") }
        RowLayout {
            visible: grid.oauth
            Layout.fillWidth: true
            Layout.minimumHeight: 34
            spacing: 6
            Text {
                textFormat: Text.PlainText
                text: "http://127.0.0.1:" + dlg.callbackPort + "/callback"
                color: Ui.strong; font.pixelSize: Ui.fontBody; font.family: Ui.mono
                HoverHandler { id: callbackHover }
                ToolTip.visible: callbackHover.hovered
                ToolTip.delay: 400
                ToolTip.text: qsTr("Register this address with the client ID")
            }
            CopyButton { text: "http://127.0.0.1:" + dlg.callbackPort + "/callback"; tip: qsTr("Copy the callback address") }
            Item { Layout.fillWidth: true }
        }
        // with a key or token
        RowName { visible: grid.key; text: qsTr("Sent as") }
        Select {
            id: schemeSel
            visible: grid.key
            Layout.fillWidth: true
            model: [qsTr("Bearer token"), qsTr("Basic (user:token)"), qsTr("Raw value")]
            readonly property var keys: ["bearer", "basic", "raw"]
            currentIndex: Math.max(0, keys.indexOf(dlg.scheme))
            onActivated: (i) => dlg.scheme = keys[i]
        }
        RowName { visible: grid.key; text: qsTr("Header") }
        Field { id: headerName; visible: grid.key; Layout.fillWidth: true; text: "Authorization" }
        RowName { visible: grid.key; text: qsTr("Key") }
        Field {
            id: keyField
            visible: grid.key
            Layout.fillWidth: true
            echoMode: TextInput.Password
            placeholderText: dlg.scheme === "basic" ? qsTr("user:token") : qsTr("Paste the key or token")
            onAccepted: if (addBtn.enabled) dlg.submit()
        }
        Item { visible: keyHelp.visible }
        Text {
            id: keyHelp
            Layout.fillWidth: true
            visible: grid.key && !!dlg.presetInfo && !!dlg.presetInfo.key_help
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: dlg.presetInfo && dlg.presetInfo.key_help ? qsTr("Where to make one: %1").arg(dlg.presetInfo.key_help) : ""
            color: Ui.secondary; font.pixelSize: Ui.fontBody
        }
    }

    // ---- where it's used ----
    RowLayout {
        visible: !dlg.signingOnly
        Layout.fillWidth: true
        Layout.topMargin: 6
        spacing: 24
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Text {
                textFormat: Text.PlainText
                text: dlg.projectId !== "" ? qsTr("This project's own") : qsTr("On for every project")
                color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
            }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: dlg.projectId !== "" ? qsTr("Only this project's agents can use it, and it's removed with the project. Tools for every project are added in Settings → Connections.")
                    : dlg.everywhere ? qsTr("Every project's agents get it; a project can switch it off for itself. Its tool names go in every agent's instructions.")
                    : qsTr("Only the projects that switch it on in their settings get it.")
                color: Ui.secondary; font.pixelSize: Ui.fontBody
            }
        }
        MiniSwitch {
            visible: dlg.projectId === ""
            Layout.alignment: Qt.AlignVCenter
            checked: dlg.everywhere
            tip: qsTr("On for every project")
            onToggled: (v) => dlg.everywhere = v
        }
    }

    // ---- the sign-in under way ----
    Rectangle {
        Layout.fillWidth: true
        visible: dlg.step !== ""
        implicitHeight: visible ? flow.implicitHeight + 24 : 0
        radius: Math.max(Ui.radius, 10)
        color: Ui.accentSoft
        border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.4)
        opacity: visible ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Ui.normal } }
        ColumnLayout {
            id: flow
            x: 14; y: 12
            width: parent.width - 28
            spacing: 10
            RowLayout {
                spacing: 10
                Spinner { size: 16; running: dlg.step === "starting" || dlg.step === "browser" || dlg.step === "finishing"; visible: running }
                Icon { visible: dlg.step === "scopes"; name: "shield-check"; size: 16; color: Ui.accent }
                Text {
                    textFormat: Text.PlainText
                    text: dlg.step === "starting" ? qsTr("Finding how to sign in…")
                        : dlg.step === "scopes" ? (dlg.scopes.length ? qsTr("It will ask for:") : qsTr("It asks for no particular access."))
                        : dlg.step === "finishing" ? qsTr("Finishing the sign-in…") : qsTr("Waiting for the browser…")
                    color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                }
            }
            Flow {
                visible: dlg.step === "scopes" && dlg.scopes.length > 0
                Layout.fillWidth: true
                spacing: 6
                Repeater {
                    model: dlg.showAllScopes ? dlg.scopes : dlg.scopes.slice(0, 8)
                    delegate: Chip { required property string modelData; text: modelData; tint: /write|delete|manage|admin/.test(modelData) ? Ui.warn : Ui.muted }
                }
                Text {
                    visible: dlg.scopes.length > 8
                    textFormat: Text.PlainText
                    text: dlg.showAllScopes ? qsTr("Show fewer") : qsTr("… Show all %1").arg(dlg.scopes.length)
                    color: Ui.link; font.pixelSize: Ui.fontSmall + 1
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: dlg.showAllScopes = !dlg.showAllScopes }
                    KeyPress { inset: false; onPressed: dlg.showAllScopes = !dlg.showAllScopes }
                }
            }
            Text {
                visible: dlg.step === "browser"
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: qsTr("Sign in and approve Switchboard in the browser; this carries on by itself. On another device, or if the browser can't come back, paste the address it ended on.")
                color: Ui.secondary; font.pixelSize: Ui.fontBody
            }
            RowLayout {
                visible: dlg.step === "scopes" || dlg.step === "browser"
                spacing: 8
                PrimaryButton {
                    visible: dlg.step === "scopes"
                    text: qsTr("Continue in browser")
                    icon: "log-in"
                    trailingIcon: "external-link"
                    onClicked: backend.continueMcp()
                }
                PrimaryButton {
                    visible: dlg.step === "browser"
                    text: dlg.pasting ? qsTr("Hide") : qsTr("Paste the address instead")
                    icon: "clipboard-paste"
                    quiet: true
                    onClicked: dlg.pasting = !dlg.pasting
                }
                PrimaryButton { text: qsTr("Cancel"); quiet: true; flat: true; onClicked: backend.cancelMcp() }
            }
            RowLayout {
                visible: dlg.pasting && dlg.step === "browser"
                Layout.fillWidth: true
                spacing: 8
                Field {
                    id: pasted
                    Layout.fillWidth: true
                    placeholderText: "http://127.0.0.1:" + dlg.callbackPort + "/callback?code=…"
                    onAccepted: if (text.trim() !== "") backend.pasteMcp(text)
                }
                PrimaryButton { text: qsTr("Finish"); enabled: pasted.text.trim() !== ""; onClicked: backend.pasteMcp(pasted.text) }
            }
        }
    }

    Text {
        visible: dlg.err !== ""
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: dlg.err
        color: Ui.bad; font.pixelSize: Ui.fontSmall + 1
    }

    footer: [
        PrimaryButton { text: qsTr("Cancel"); quiet: true; onClicked: dlg.close() },
        PrimaryButton {
            id: addBtn
            visible: dlg.step === "" && !(dlg.signingOnly && !dlg.needClient)
            text: dlg.auth === "oauth" ? qsTr("Continue") : qsTr("Add")
            busy: dlg.busy
            enabled: !dlg.busy && name.text.trim() !== "" && address.text.trim() !== "" && (dlg.auth !== "header" || keyField.text !== "")
                     && (!dlg.needClient || clientId.text.trim() !== "")
            onClicked: dlg.submit()
        },
        PrimaryButton {
            visible: dlg.step === "" && dlg.signingOnly && !dlg.needClient
            text: qsTr("Try again")
            onClicked: dlg.startSignIn()
        }
    ]
}
