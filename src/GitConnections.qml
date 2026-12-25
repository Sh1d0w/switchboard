import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Settings → Git: connect GitHub (several named accounts, each a private GitHub App or a
// fine-grained token) or GitLab (an access token), with a guided setup that explains each step.
// A GitHub account can be renamed, and a token account can have its token replaced in place.
ColumnLayout {
    id: git
    spacing: 18

    property string provider: "github"
    readonly property var githubs: backend.connections.filter(c => c.kind === "github")
    readonly property var gitlabs: backend.connections.filter(c => c.kind === "gitlab")
    property var repoCounts: ({})
    property int glStep: 1
    property bool glSelfHosted: false
    property bool busy: false
    property string err: ""
    // GitHub accounts that don't work: an expired or refused token, an app not installed yet.
    readonly property var ghBroken: githubs.filter(c => !c.ready || c.expiry === "expired")
    readonly property bool ghTokenTrouble: ghBroken.some(c => c.auth === "pat")

    // Repository counts, fetched once per ready connection (the rows ask as they appear).
    property var countsAsked: ({}) // connection id -> true while its count is on the way
    function countRepos(c) {
        if (!c || !c.ready || repoCounts[c.id] !== undefined || countsAsked[c.id]) return
        countsAsked[c.id] = true
        backend.request("GET", "/connections/" + c.id + "/repos", null, (e, r) => {
            delete countsAsked[c.id]
            const m = Object.assign({}, repoCounts)
            m[c.id] = e ? -1 : (r || []).length
            repoCounts = m
        })
    }
    function forgetCount(id) {
        const m = Object.assign({}, repoCounts)
        delete m[id]
        repoCounts = m
    }

    // Adding a GitHub account: its name, then the way it signs in ("app" or "pat").
    property bool ghAdding: false
    property string ghAuth: "app"
    property int ghStep: 1
    property string ghNameErr: "" // the server's word on the name (taken meanwhile), shown at step 1
    readonly property bool ghFormOpen: githubs.length === 0 || ghAdding

    // One row is edited at a time: renamed, or its token replaced. What's typed lives here, not
    // in the row, because the rows are rebuilt whenever the list reloads (e.g. on coming back
    // from the browser with a new token).
    property string renaming: ""    // the id of the connection being renamed
    property string renameDraft: ""
    property string replacing: ""   // the id of the connection whose token is being replaced
    property string tokenDraft: ""
    property string rowBusy: ""     // the id of the connection a rename or replacement is saving
    property string rowErr: ""      // why that failed, shown under the field
    function startRename(c) {
        if (rowBusy) return
        replacing = ""; tokenDraft = ""; rowErr = ""
        renameDraft = c.name || ""
        renaming = c.id
    }
    function hasToken(c) { return !!c && c.kind === "github" && c.auth === "pat" } // (an app has none to replace)
    // The server's page for giving a GitHub App Switchboard's icon (GitHub has no API for an
    // app's logo: it's uploaded on the app's settings page). switchboard-core: internal/api/api.go
    // (connectRoutes, /connect/github/icon); a server before it answers 404.
    function iconPage(c) {
        return backend.serverUrl.replace(/\/+$/, "") + "/connect/github/icon?connection=" + encodeURIComponent(c.id)
    }
    function startReplace(c) {
        if (rowBusy || !hasToken(c)) return
        renaming = ""; renameDraft = ""; rowErr = ""
        tokenDraft = ""
        replacing = c.id
    }
    function closeRowEditor() {
        if (rowBusy) return
        renaming = ""; renameDraft = ""
        replacing = ""; tokenDraft = ""
        rowErr = ""
    }
    // (a connection removed while its editor is open, here or on another device)
    onGithubsChanged: {
        const open = renaming || replacing
        if (open && !rowBusy && !githubs.some(c => c.id === open)) closeRowEditor()
    }

    // Names are required and unique (case and spaces aside); `except` is the one being renamed.
    // Counted like the server does: runs of spaces as one, 60 characters (code points) at most.
    // The server checks too and has the last word.
    function cleanName(name) { return (name || "").trim().split(/\s+/).join(" ") }
    function nameProblem(name, except) {
        const n = cleanName(name).toLowerCase()
        if (!n) return qsTr("Give it a name, like “Work” or “Personal”.")
        if ([...cleanName(name)].length > 60) return qsTr("Keep it to 60 characters.") // (spread goes by code point; Array.from doesn't here)
        if (backend.connections.some(c => c.id !== except && cleanName(c.name).toLowerCase() === n))
            return qsTr("Another connection is already called that.")
        return ""
    }
    function rename(c, name) {
        if (rowBusy || nameProblem(name, c.id)) return
        rowBusy = c.id
        rowErr = ""
        backend.requestConfirmed("PATCH", "/connections/" + c.id, { name: cleanName(name) }, qsTr("Rename this connection"), (e) => {
            rowBusy = ""
            if (e === "cancelled") return // (given up: the form stays, as it was)
            if (e) { rowErr = e; return } // the field stays, with what was typed
            if (renaming === c.id) { renaming = ""; renameDraft = "" }
            backend.loadConnections()
        })
    }
    // A new token for the same account (the old one expired or was revoked): the connection,
    // and the projects that use it, stay as they are.
    function replaceToken(c) {
        const token = tokenDraft.trim()
        if (rowBusy || !hasToken(c) || replacing !== c.id || !token) return
        rowBusy = c.id
        rowErr = ""
        backend.requestConfirmed("PATCH", "/connections/" + c.id, { token: token }, qsTr("Replace this connection's token"), (e) => {
            rowBusy = ""
            if (e === "cancelled") return // (given up: the form stays, as it was)
            if (e) { rowErr = e; return } // the field stays, with what was pasted
            tokenDraft = ""
            if (replacing === c.id) replacing = ""
            forgetCount(c.id)
            backend.loadConnections()
        })
    }

    function resetGitHubForm() { ghAdding = false; ghStep = 1; ghAuth = "app"; ghName.text = ""; ghToken.text = ""; ghNameErr = "" }
    // A refused name (taken since the form was filled in) is fixed at step 1; the name and
    // the token stay. Anything else goes to the banner.
    function addFailed(status, e) {
        if (status === 409 || /^(the connection name|give the connection a name)/.test(e)) {
            ghNameErr = e
            ghStep = 1
            ghName.forceActiveFocus()
            backend.loadConnections()
        } else {
            err = e
        }
    }
    function createGitHubApp() {
        if (busy || nameProblem(ghName.text, "")) return
        busy = true
        err = ""
        backend.connectGitHub(cleanName(ghName.text), (status, e) => {
            busy = false
            if (e === "cancelled") return // (given up: the form stays, as it was)
            if (e) { addFailed(status, e); return }
            resetGitHubForm() // the rest happens in the browser
        })
    }
    function connectGitHubToken() {
        const token = ghToken.text.trim()
        if (busy || !token || nameProblem(ghName.text, "")) return
        busy = true
        err = ""
        backend.requestConfirmed("POST", "/connections/github/token", { name: cleanName(ghName.text), token: token }, qsTr("Connect GitHub with a token"), (e, d, status) => {
            busy = false
            if (e === "cancelled") return // (given up: the form stays, as it was)
            if (e) { addFailed(status, e); return }
            resetGitHubForm() // (clears the token too: only now)
            backend.loadConnections()
        })
    }

    // Re-check when the window regains focus: the user finishes GitHub steps in the browser.
    // (Only a return: the window's first activation comes with the start's own load.)
    Connections {
        target: Qt.application
        property bool beenActive: false
        property bool away: false
        function onStateChanged() {
            if (Qt.application.state === Qt.ApplicationActive) {
                if (away)
                    backend.loadConnections()
                beenActive = true
                away = false
            } else if (beenActive) {
                away = true
            }
        }
    }

    // ---- intro + trust note ----
    SettingsSection {
        description: qsTr("Connect a Git host to pick repositories for your projects from a list. Switchboard clones them on this computer and hands each chat its own copy.")
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Icon { name: "shield-check"; size: 14; color: Ui.ok; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("Credentials stay on this computer. Agents never see them: their containers get only the repository files, and Switchboard pushes their branches.")
                color: Ui.text
                font.pixelSize: Ui.fontSmall + 1
                wrapMode: Text.Wrap
            }
        }
    }

    // ---- provider choice ----
    RowLayout {
        Layout.fillWidth: true
        spacing: 10
        Repeater {
            model: [
                { key: "github", name: "GitHub", icon: "git-pull-request",
                  status: git.githubs.length === 0 ? qsTr("Not connected")
                        : git.ghBroken.length === 0 ? qsTr("Connected · %1").arg(git.githubs.map(c => c.name || c.account).join(", "))
                        : git.ghTokenTrouble ? qsTr("Needs attention · %1").arg(git.ghBroken.map(c => c.name || c.account).join(", "))
                        : qsTr("Finish setup · %1").arg(git.ghBroken.map(c => c.name || c.account).join(", ")),
                  lamp: git.githubs.length === 0 ? Ui.muted : git.ghTokenTrouble ? Ui.bad
                        : git.ghBroken.length > 0 || git.githubs.some(c => c.expiry === "soon") ? Ui.warn : Ui.ok },
                { key: "gitlab", name: "GitLab", icon: "git-merge",
                  status: git.gitlabs.length ? qsTr("Connected · %1").arg(git.gitlabs.map(c => c.account).join(", ")) : qsTr("Not connected"),
                  lamp: git.gitlabs.length ? Ui.ok : Ui.muted }
            ]
            delegate: Rectangle {
                required property var modelData
                readonly property bool sel: git.provider === modelData.key
                readonly property color lamp: modelData.lamp
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                implicitHeight: 64
                radius: Math.max(Ui.radius, 10)
                color: sel ? Ui.accentSoft : pHover.hovered ? Qt.tint(Ui.surface, Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.6)) : Ui.surface
                border.color: sel ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.6) : Ui.line
                Behavior on color { ColorAnimation { duration: Ui.normal } }
                Behavior on border.color { ColorAnimation { duration: Ui.normal } }
                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 14
                    spacing: 12
                    IconTile { icon: modelData.icon; tint: sel ? Ui.accent : Ui.text; status: parent.parent.lamp }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text { textFormat: Text.PlainText; text: modelData.name; color: sel ? Ui.accent : Ui.strong; font.pixelSize: Ui.fontBody + 1; font.weight: Font.DemiBold }
                        Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: modelData.status; color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1; elide: Text.ElideRight }
                    }
                }
                HoverHandler { id: pHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: { git.provider = modelData.key; git.err = "" } }
                KeyPress { inset: false; corner: parent.radius; onPressed: { git.provider = modelData.key; git.err = "" } }
            }
        }
    }

    // ================= GitHub =================
    SettingsCard { // connected accounts, each with its own name
        visible: git.provider === "github" && git.githubs.length > 0
        padding: 0
        spacing: 0
        Repeater {
            model: git.githubs
            delegate: SettingsListRow {
                id: ghRow
                required property var modelData
                required property int index
                readonly property bool pat: modelData.auth === "pat"
                readonly property var expiry: Ui.tokenExpiry(modelData)
                readonly property bool editing: git.renaming === modelData.id
                readonly property bool replacing: pat && git.replacing === modelData.id
                readonly property bool saving: git.rowBusy === modelData.id
                // a token GitHub refuses (revoked, or its permissions changed); expired has its own badge
                readonly property bool refused: pat && !modelData.ready && expiry.state !== "expired"
                function focusEditor() {
                    if (editing) renameField.forceActiveFocus()
                    else if (replacing) replaceField.forceActiveFocus()
                }
                onEditingChanged: focusEditor()
                onReplacingChanged: focusEditor()
                Component.onCompleted: { git.countRepos(modelData); focusEditor() } // (a rebuilt row takes its editor up again)
                divider: index > 0
                title: Ui.connLabel({ kind: "github", name: modelData.name })
                subtitle: [modelData.account ? "@" + modelData.account : "",
                           pat ? qsTr("Fine-grained token") : qsTr("GitHub App"),
                           !modelData.ready ? (modelData.error || qsTr("Finish setup: choose repositories"))
                           : git.repoCounts[modelData.id] >= 0 ? (git.repoCounts[modelData.id] === 1 ? qsTr("1 repository") : qsTr("%1 repositories").arg(git.repoCounts[modelData.id])) : ""
                          ].filter(x => x).join("  ·  ")
                leadingWidth: 34
                leading: IconTile {
                    icon: "git-pull-request"
                    status: ghRow.expiry.state === "expired" ? Ui.bad : ghRow.expiry.state === "soon" || !modelData.ready ? Ui.warn : Ui.ok
                }
                badges: Chip {
                    visible: ghRow.expiry.state !== "" || ghRow.refused
                    icon: "triangle-alert"
                    filled: true
                    tint: ghRow.expiry.state === "soon" && !ghRow.refused ? Ui.warn : Ui.bad
                    text: ghRow.refused ? qsTr("Token not accepted")
                          : ghRow.expiry.state === "expired" ? qsTr("Token expired")
                          : ghRow.expiry.days <= 1 ? qsTr("Expires within a day") : qsTr("Expires in %1 days").arg(ghRow.expiry.days)
                    tip: qsTr("Create a new fine-grained token on GitHub, then choose Replace token on this account. Its projects keep working.")
                    clickable: true
                    onClicked: git.startReplace(modelData)
                }
                actionsWidth: 222
                actions: RowLayout {
                    spacing: 4
                    IconButton { icon: "pencil"; tip: qsTr("Rename"); active: ghRow.editing; onClicked: ghRow.editing ? git.closeRowEditor() : git.startRename(modelData) }
                    IconButton {
                        objectName: "replaceToken"
                        visible: ghRow.pat // (an app has no token to replace)
                        icon: "key-round"
                        tip: qsTr("Replace token")
                        active: ghRow.replacing
                        onClicked: ghRow.replacing ? git.closeRowEditor() : git.startReplace(modelData)
                    }
                    IconButton {
                        objectName: "setAppIcon"
                        visible: !ghRow.pat // (a token has no app to give a logo)
                        icon: "image"
                        tip: qsTr("Set its icon on GitHub")
                        onClicked: backend.openLink(git.iconPage(modelData))
                    }
                    IconButton {
                        icon: "external-link"
                        tip: ghRow.pat ? qsTr("Token settings on GitHub") : qsTr("Choose repositories on GitHub")
                        onClicked: backend.openLink(ghRow.pat ? "https://github.com/settings/personal-access-tokens" : modelData.detail)
                    }
                    ConfirmButton {
                        text: qsTr("Disconnect")
                        confirmText: qsTr("Click again")
                        implicitHeight: 28
                        onConfirmed: {
                            const appPage = ghRow.pat ? "" : modelData.settings
                            backend.requestConfirmed("DELETE", "/connections/" + modelData.id, null, qsTr("Remove this connection"), (e) => {
                                if (e === "cancelled") return // (given up: the connection stays)
                                git.err = e || ""
                                backend.loadConnections()
                                if (!e && appPage) backend.openLink(appPage) // the app itself is deleted on GitHub
                            })
                        }
                    }
                }
                // rename in place
                ColumnLayout {
                    visible: ghRow.editing
                    Layout.fillWidth: true
                    spacing: 4
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Field {
                            id: renameField
                            objectName: "renameField"
                            Layout.fillWidth: true
                            placeholderText: qsTr("Name, e.g. Work")
                            readOnly: ghRow.saving
                            onTextChanged: if (ghRow.editing) git.renameDraft = text
                            onAccepted: git.rename(modelData, text)
                            Keys.onEscapePressed: git.closeRowEditor()
                            Binding on text { value: ghRow.editing ? git.renameDraft : "" }
                        }
                        PrimaryButton {
                            text: qsTr("Save")
                            busy: ghRow.saving && ghRow.editing
                            enabled: git.nameProblem(renameField.text, modelData.id) === ""
                            onClicked: git.rename(modelData, renameField.text)
                        }
                        PrimaryButton { text: qsTr("Cancel"); quiet: true; enabled: !ghRow.saving; onClicked: git.closeRowEditor() }
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        visible: text !== "" && renameField.text !== ""
                        text: git.nameProblem(renameField.text, modelData.id)
                        color: Ui.warn
                        font.pixelSize: Ui.fontSmall
                        wrapMode: Text.Wrap
                    }
                    Text {
                        objectName: "renameError"
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        visible: ghRow.editing && git.rowErr !== ""
                        text: git.rowErr
                        color: Ui.bad
                        font.pixelSize: Ui.fontSmall + 1
                        wrapMode: Text.Wrap
                    }
                }
                // replace the token in place (fine-grained token accounts only)
                ColumnLayout {
                    visible: ghRow.replacing
                    Layout.fillWidth: true
                    spacing: 6
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: Ui.secondary
                        font.pixelSize: Ui.fontSmall + 1
                        text: qsTr("Paste a new token for @%1. The account keeps its name, and its projects keep working.").arg(modelData.account)
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Field {
                            id: replaceField
                            objectName: "replaceField"
                            Layout.fillWidth: true
                            placeholderText: "github_pat_…"
                            echoMode: TextInput.Password
                            readOnly: ghRow.saving
                            onTextChanged: if (ghRow.replacing) git.tokenDraft = text
                            onAccepted: git.replaceToken(modelData)
                            Keys.onEscapePressed: git.closeRowEditor()
                            Binding on text { value: ghRow.replacing ? git.tokenDraft : "" }
                        }
                        PrimaryButton {
                            objectName: "replaceSave"
                            text: qsTr("Replace")
                            busy: ghRow.saving && ghRow.replacing
                            enabled: git.tokenDraft.trim() !== ""
                            onClicked: git.replaceToken(modelData)
                        }
                        PrimaryButton { objectName: "replaceCancel"; text: qsTr("Cancel"); quiet: true; enabled: !ghRow.saving; onClicked: git.closeRowEditor() }
                    }
                    Text {
                        objectName: "replaceError"
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        visible: ghRow.replacing && git.rowErr !== ""
                        text: git.rowErr
                        color: Ui.bad
                        font.pixelSize: Ui.fontSmall + 1
                        wrapMode: Text.Wrap
                    }
                }
            }
        }
    }
    PrimaryButton {
        visible: git.provider === "github" && !git.ghFormOpen
        text: qsTr("Add GitHub account")
        icon: "plus"
        quiet: true
        onClicked: { git.ghAdding = true; git.ghStep = 1; ghName.forceActiveFocus() }
    }
    SettingsCard { // add an account: name, sign-in method, then its steps
        visible: git.provider === "github" && git.ghFormOpen
        padding: 20
        spacing: 0
        StepItem {
            Layout.fillWidth: true
            number: 1
            title: qsTr("Name this account")
            summary: ghName.text.trim() + "  ·  " + (git.ghAuth === "pat" ? qsTr("Fine-grained token") : qsTr("GitHub App"))
            state_: git.ghStep === 1 ? 1 : 2
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Ui.text
                font.pixelSize: Ui.fontSmall + 1
                text: qsTr("The name tells your GitHub accounts apart when you pick repositories, e.g. “Work” or “Personal”.")
            }
            Field {
                id: ghName
                Layout.fillWidth: true
                placeholderText: qsTr("Name, e.g. Work")
                onTextEdited: git.ghNameErr = ""
                onAccepted: if (!git.nameProblem(text, "")) git.ghStep = 2
            }
            Text {
                objectName: "ghNameProblem"
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: ghName.text !== "" && text !== ""
                text: git.nameProblem(ghName.text, "") || git.ghNameErr
                color: Ui.warn
                font.pixelSize: Ui.fontSmall
                wrapMode: Text.Wrap
            }
            Text { textFormat: Text.PlainText; text: qsTr("How it signs in"); color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.DemiBold; Layout.topMargin: 4 }
            Row {
                spacing: 8
                Repeater {
                    model: [{ k: "app", t: qsTr("GitHub App (recommended)") }, { k: "pat", t: qsTr("Fine-grained token") }]
                    delegate: Chip {
                        required property var modelData
                        text: modelData.t
                        filled: git.ghAuth === modelData.k
                        tint: git.ghAuth === modelData.k ? Ui.accent : Ui.muted
                        clickable: true
                        implicitHeight: 28
                        onClicked: git.ghAuth = modelData.k
                    }
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Ui.secondary
                font.pixelSize: Ui.fontSmall + 1
                text: git.ghAuth === "pat"
                      ? qsTr("Paste a token you create on GitHub. Quicker to set up; pull requests and pushes show as you. Tokens expire: Switchboard warns you a week before.")
                      : qsTr("A private app on your account with short-lived tokens; pull requests and pushes show as the app.")
            }
            RowLayout {
                spacing: 8
                PrimaryButton { text: qsTr("Continue"); enabled: git.nameProblem(ghName.text, "") === ""; onClicked: git.ghStep = 2 }
                // (with no account yet the form is always there: Cancel then empties it)
                PrimaryButton {
                    visible: git.githubs.length > 0 || ghName.text !== "" || ghToken.text !== "" || git.ghAuth !== "app"
                    text: qsTr("Cancel")
                    quiet: true
                    onClicked: git.resetGitHubForm()
                }
            }
        }
        StepItem {
            Layout.fillWidth: true
            number: 2
            last: git.ghAuth === "app"
            title: git.ghAuth === "pat" ? qsTr("Create a fine-grained token") : qsTr("Create your private Switchboard app")
            state_: git.ghStep < 2 ? 0 : git.ghStep === 2 ? 1 : 2
            summary: qsTr("Token created.")
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Ui.text
                font.pixelSize: Ui.fontSmall + 1
                lineHeight: 1.2
                text: git.ghAuth === "pat"
                      ? qsTr("On GitHub, create a fine-grained token, pick the repositories Switchboard may use, and give it these repository permissions:")
                      : qsTr("Your browser opens GitHub with a ready-made app. Confirm its name, then install it on your account or an organisation and pick the repositories. The app belongs to your account, is private, has no webhooks, and asks only for:")
            }
            Repeater {
                // (what the server's GitHub App manifest asks for, and what ConnectGitHubToken needs)
                model: git.ghAuth === "pat" ? [
                    [qsTr("Contents · read & write"), qsTr("clone and push the agents' branches")],
                    [qsTr("Pull requests · read & write"), qsTr("open pull requests for finished work")],
                    [qsTr("Issues · read & write"), qsTr("read and comment on issues")],
                    [qsTr("Workflows · read & write"), qsTr("optional: push changes to GitHub Actions workflows, which GitHub may run with the secrets the repository can use")],
                    [qsTr("Commit statuses · read"), qsTr("see results that CI reports as statuses")],
                    [qsTr("Metadata · read"), qsTr("list those repositories (GitHub adds it by itself)")]
                ] : [
                    [qsTr("Contents · read & write"), qsTr("clone the repositories you allow and push the agents' branches")],
                    [qsTr("Pull requests · read & write"), qsTr("open pull requests for finished work")],
                    [qsTr("Issues · read & write"), qsTr("read and comment on issues")],
                    [qsTr("Workflows · read & write"), qsTr("push changes to GitHub Actions workflows, which GitHub may run with the secrets the repository can use")],
                    [qsTr("Checks, Commit statuses · read"), qsTr("show whether a pull request's checks pass")],
                    [qsTr("Metadata · read"), qsTr("list those repositories")]
                ]
                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 8
                    Rectangle { width: 5; height: 5; radius: 2.5; color: Ui.accent; Layout.alignment: Qt.AlignTop; Layout.topMargin: 6 }
                    Text {
                        objectName: "ghPermission"
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        font.pixelSize: Ui.fontSmall + 1
                        textFormat: Text.StyledText
                        color: Ui.secondary
                        text: "<b><font color='" + Ui.strong + "'>" + modelData[0] + "</font></b> — " + modelData[1]
                    }
                }
            }
            Text {
                textFormat: Text.PlainText
                visible: git.ghAuth === "pat"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Ui.secondary
                font.pixelSize: Ui.fontSmall + 1
                text: qsTr("GitHub has no Checks permission for fine-grained tokens, so results from check runs (GitHub Actions, for one) show as unknown. A GitHub App can read them.")
            }
            RowLayout {
                spacing: 8
                PrimaryButton {
                    objectName: "ghCreateApp"
                    visible: git.ghAuth === "app"
                    text: qsTr("Create app on GitHub")
                    trailingIcon: "external-link"
                    busy: git.busy
                    onClicked: git.createGitHubApp()
                }
                PrimaryButton {
                    visible: git.ghAuth === "pat"
                    text: qsTr("Open GitHub token page")
                    trailingIcon: "external-link"
                    onClicked: backend.openLink("https://github.com/settings/personal-access-tokens/new")
                }
                PrimaryButton { visible: git.ghAuth === "pat"; text: qsTr("I have a token"); quiet: true; onClicked: { git.ghStep = 3; ghToken.forceActiveFocus() } }
            }
            RowLayout { // (flat buttons: pulled left so the label lines up with the text above)
                spacing: 8
                PrimaryButton { objectName: "ghBack2"; text: qsTr("Back"); icon: "arrow-left"; quiet: true; flat: true; Layout.leftMargin: -12; enabled: !git.busy; onClicked: { git.ghStep = 1; ghName.forceActiveFocus() } }
                PrimaryButton { text: qsTr("Cancel"); quiet: true; flat: true; enabled: !git.busy; onClicked: git.resetGitHubForm() }
            }
        }
        StepItem {
            Layout.fillWidth: true
            visible: git.ghAuth === "pat"
            number: 3
            last: true
            title: qsTr("Paste it here")
            state_: git.ghStep < 3 ? 0 : 1
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Ui.text
                font.pixelSize: Ui.fontSmall + 1
                text: qsTr("GitHub shows the token once. Switchboard checks it right away and shows which account it belongs to and when it expires.")
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Field {
                    id: ghToken
                    Layout.fillWidth: true
                    placeholderText: "github_pat_…"
                    echoMode: TextInput.Password
                    readOnly: git.busy
                    onAccepted: git.connectGitHubToken()
                }
                PrimaryButton { text: qsTr("Connect"); busy: git.busy; enabled: ghToken.text.trim() !== ""; onClicked: git.connectGitHubToken() }
            }
            RowLayout {
                spacing: 8
                PrimaryButton { objectName: "ghBack3"; text: qsTr("Back"); icon: "arrow-left"; quiet: true; flat: true; Layout.leftMargin: -12; enabled: !git.busy; onClicked: git.ghStep = 2 }
                PrimaryButton { text: qsTr("Cancel"); quiet: true; flat: true; enabled: !git.busy; onClicked: git.resetGitHubForm() }
            }
        }
    }

    // ================= GitLab =================
    SettingsCard { // connected accounts
        visible: git.provider === "gitlab" && git.gitlabs.length > 0
        padding: 0
        spacing: 0
        Repeater {
            model: git.gitlabs
            delegate: SettingsListRow {
                required property var modelData
                required property int index
                Component.onCompleted: git.countRepos(modelData)
                divider: index > 0
                title: "@" + modelData.account
                subtitle: modelData.base_url + (git.repoCounts[modelData.id] >= 0 ? "  ·  " + (git.repoCounts[modelData.id] === 1 ? qsTr("1 repository") : qsTr("%1 repositories").arg(git.repoCounts[modelData.id])) : "")
                leadingWidth: 34
                leading: IconTile { icon: "user"; status: Ui.ok }
                actionsWidth: 150
                actions: ConfirmButton {
                    text: qsTr("Disconnect")
                    confirmText: qsTr("Click again")
                    implicitHeight: 28
                    onConfirmed: backend.requestConfirmed("DELETE", "/connections/" + modelData.id, null, qsTr("Remove this connection"), (e) => { if (e === "cancelled") return; git.err = e || ""; backend.loadConnections() })
                }
            }
        }
    }
    SettingsCard {
        visible: git.provider === "gitlab"
        padding: 20
        spacing: 0
        StepItem {
            Layout.fillWidth: true
            number: 1
            title: qsTr("Where is your GitLab?")
            summary: git.glSelfHosted ? glUrl.text : "gitlab.com"
            state_: git.glStep === 1 ? 1 : 2
            Row {
                spacing: 8
                Repeater {
                    model: [{ k: false, t: "gitlab.com" }, { k: true, t: qsTr("Self-hosted") }]
                    delegate: Chip {
                        required property var modelData
                        text: modelData.t
                        filled: git.glSelfHosted === modelData.k
                        tint: git.glSelfHosted === modelData.k ? Ui.accent : Ui.muted
                        clickable: true
                        implicitHeight: 28
                        onClicked: git.glSelfHosted = modelData.k
                    }
                }
            }
            Field {
                id: glUrl
                visible: git.glSelfHosted
                Layout.fillWidth: true
                placeholderText: "https://gitlab.example.com"
            }
            PrimaryButton {
                text: qsTr("Continue")
                enabled: !git.glSelfHosted || /^https?:\/\/.+/.test(glUrl.text.trim())
                onClicked: git.glStep = 2
            }
        }
        StepItem {
            Layout.fillWidth: true
            number: 2
            title: qsTr("Create an access token")
            summary: qsTr("Token created.")
            state_: git.glStep < 2 ? 0 : git.glStep === 2 ? 1 : 2
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Ui.text
                font.pixelSize: Ui.fontSmall + 1
                text: qsTr("The button opens GitLab's token page with everything filled in. Check it and press Create:")
            }
            Repeater {
                model: [
                    [qsTr("Name"), "Switchboard"],
                    [qsTr("Expiration"), qsTr("up to a year; Switchboard tells you when it stops working")],
                    ["api", qsTr("list your projects and open merge requests")],
                    ["read_repository", qsTr("clone repositories")],
                    ["write_repository", qsTr("push the agents' branches")]
                ]
                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 10
                    Text { textFormat: Text.PlainText; text: modelData[0]; color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.family: modelData[0].indexOf("_") > 0 ? Ui.mono : Qt.application.font.family; Layout.preferredWidth: 130 }
                    Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: modelData[1]; color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap }
                }
            }
            RowLayout {
                spacing: 8
                PrimaryButton {
                    text: qsTr("Open GitLab token page")
                    trailingIcon: "external-link"
                    onClicked: backend.openLink((git.glSelfHosted ? glUrl.text.trim().replace(/\/+$/, "") : "https://gitlab.com")
                                                + "/-/user_settings/personal_access_tokens?name=Switchboard&scopes=api,read_repository,write_repository")
                }
                PrimaryButton { text: qsTr("I have a token"); quiet: true; onClicked: { git.glStep = 3; glToken.forceActiveFocus() } }
            }
        }
        StepItem {
            Layout.fillWidth: true
            number: 3
            last: true
            title: qsTr("Paste it here")
            state_: git.glStep < 3 ? 0 : 1
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Ui.text
                font.pixelSize: Ui.fontSmall + 1
                text: qsTr("GitLab shows the token once. Switchboard checks it right away and shows which account it belongs to.")
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Field {
                    id: glToken
                    Layout.fillWidth: true
                    placeholderText: "glpat-…"
                    echoMode: TextInput.Password
                    onAccepted: if (text.trim()) connectGitLab()
                }
                PrimaryButton { text: qsTr("Connect"); busy: git.busy; enabled: glToken.text.trim() !== ""; onClicked: connectGitLab() }
            }
        }
    }

    ErrorBanner { text: git.err; onDismissed: git.err = "" }

    function connectGitLab() {
        busy = true
        err = ""
        backend.requestConfirmed("POST", "/connections/gitlab", { base_url: glSelfHosted ? glUrl.text.trim() : "https://gitlab.com", token: glToken.text.trim() }, qsTr("Connect GitLab"), (e, c) => {
            busy = false
            if (e === "cancelled") return // (given up: the form stays, as it was)
            if (e) { err = e; return }
            glToken.text = ""
            glStep = 1
            backend.loadConnections()
        })
    }
}
