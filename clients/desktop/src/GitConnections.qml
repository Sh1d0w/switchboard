import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Settings → Git: connect GitHub (a private GitHub App) or GitLab (an access token), with a
// guided setup that explains each step and advances by itself as the connection appears.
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

    function countRepos(c) {
        if (!c || !c.ready || repoCounts[c.id] !== undefined) return
        backend.request("GET", "/connections/" + c.id + "/repos", null, (e, r) => {
            const m = Object.assign({}, repoCounts)
            m[c.id] = e ? -1 : (r || []).length
            repoCounts = m
        })
    }
    Component.onCompleted: { githubs.forEach(countRepos); gitlabs.forEach(countRepos) }

    // Adding a GitHub account: its name, then the way it signs in ("app" or "pat").
    property bool ghAdding: false
    property string ghAuth: "app"
    property int ghStep: 1
    property string renaming: "" // the id of the connection being renamed
    readonly property bool ghFormOpen: githubs.length === 0 || ghAdding

    // Names are required and unique (case and spaces aside); `except` is the one being renamed.
    // The server checks too and has the last word.
    function nameProblem(name, except) {
        const n = (name || "").trim().toLowerCase()
        if (!n) return qsTr("Give it a name, like “Work” or “Personal”.")
        if (n.length > 60) return qsTr("Keep it to 60 characters.")
        if (backend.connections.some(c => c.id !== except && (c.name || "").trim().toLowerCase() === n))
            return qsTr("Another connection is already called that.")
        return ""
    }
    function rename(c, name) {
        if (nameProblem(name, c.id)) return
        backend.request("PATCH", "/connections/" + c.id, { name: name.trim() }, (e) => {
            err = e || ""
            if (!e) renaming = ""
            backend.loadConnections()
        })
    }
    function resetGitHubForm() { ghAdding = false; ghStep = 1; ghAuth = "app"; ghName.text = ""; ghToken.text = "" }
    function connectGitHubToken() {
        busy = true
        err = ""
        backend.request("POST", "/connections/github/token", { name: ghName.text.trim(), token: ghToken.text.trim() }, (e) => {
            busy = false
            ghToken.text = ""
            if (e) { err = e; return }
            resetGitHubForm()
            backend.loadConnections()
        })
    }

    // Re-check when the window regains focus: the user finishes GitHub steps in the browser.
    Connections {
        target: Qt.application
        function onStateChanged() { if (Qt.application.state === Qt.ApplicationActive) backend.loadConnections() }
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
                        : git.githubs.some(c => c.ready) ? qsTr("Connected · %1").arg(git.githubs.map(c => c.name || c.account).join(", ")) : qsTr("Finish setup") },
                { key: "gitlab", name: "GitLab", icon: "git-merge",
                  status: git.gitlabs.length ? qsTr("Connected · %1").arg(git.gitlabs.map(c => c.account).join(", ")) : qsTr("Not connected") }
            ]
            delegate: Rectangle {
                required property var modelData
                readonly property bool sel: git.provider === modelData.key
                readonly property color lamp: modelData.status.startsWith(qsTr("Connected")) ? Ui.ok : modelData.status === qsTr("Finish setup") ? Ui.warn : Ui.muted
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
                        Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: modelData.status; color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; elide: Text.ElideRight }
                    }
                }
                HoverHandler { id: pHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: { git.provider = modelData.key; git.err = "" } }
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
                onEditingChanged: if (editing) { renameField.text = modelData.name || ""; renameField.forceActiveFocus() }
                Component.onCompleted: git.countRepos(modelData)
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
                    visible: ghRow.expiry.state !== ""
                    icon: "triangle-alert"
                    filled: true
                    tint: ghRow.expiry.state === "expired" ? Ui.bad : Ui.warn
                    text: ghRow.expiry.state === "expired" ? qsTr("Token expired")
                          : ghRow.expiry.days <= 1 ? qsTr("Expires within a day") : qsTr("Expires in %1 days").arg(ghRow.expiry.days)
                    tip: qsTr("Create a new fine-grained token on GitHub, then add it here and disconnect this one.")
                }
                actionsWidth: 190
                actions: RowLayout {
                    spacing: 4
                    IconButton { icon: "pencil"; tip: qsTr("Rename"); onClicked: git.renaming = modelData.id }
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
                            backend.request("DELETE", "/connections/" + modelData.id, null, (e) => {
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
                            Layout.fillWidth: true
                            placeholderText: qsTr("Name, e.g. Work")
                            onAccepted: git.rename(modelData, text)
                            Keys.onEscapePressed: git.renaming = ""
                        }
                        PrimaryButton { text: qsTr("Save"); enabled: git.nameProblem(renameField.text, modelData.id) === ""; onClicked: git.rename(modelData, renameField.text) }
                        PrimaryButton { text: qsTr("Cancel"); quiet: true; onClicked: git.renaming = "" }
                    }
                    Text {
                        textFormat: Text.PlainText
                        visible: text !== "" && renameField.text !== ""
                        text: git.nameProblem(renameField.text, modelData.id)
                        color: Ui.warn
                        font.pixelSize: Ui.fontSmall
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
                onAccepted: if (!git.nameProblem(text, "")) git.ghStep = 2
            }
            Text {
                textFormat: Text.PlainText
                visible: ghName.text !== "" && text !== ""
                text: git.nameProblem(ghName.text, "")
                color: Ui.warn
                font.pixelSize: Ui.fontSmall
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
                color: Ui.muted
                font.pixelSize: Ui.fontSmall + 1
                text: git.ghAuth === "pat"
                      ? qsTr("Paste a token you create on GitHub. Quicker to set up; pull requests and pushes show as you. Tokens expire: Switchboard warns you a week before.")
                      : qsTr("A private app on your account with short-lived tokens; pull requests and pushes show as the app.")
            }
            RowLayout {
                spacing: 8
                PrimaryButton { text: qsTr("Continue"); enabled: git.nameProblem(ghName.text, "") === ""; onClicked: git.ghStep = 2 }
                PrimaryButton { visible: git.githubs.length > 0; text: qsTr("Cancel"); quiet: true; onClicked: git.resetGitHubForm() }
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
                model: git.ghAuth === "pat" ? [
                    [qsTr("Contents · read & write"), qsTr("clone and push the agents' branches")],
                    [qsTr("Pull requests · read & write"), qsTr("open pull requests for finished work")],
                    [qsTr("Issues · read & write"), qsTr("read and comment on issues")],
                    [qsTr("Checks, Commit statuses · read"), qsTr("show whether checks pass")],
                    [qsTr("Metadata · read"), qsTr("list those repositories")]
                ] : [
                    [qsTr("Contents · read & write"), qsTr("clone the repositories you allow and push the agents' branches when you say so")],
                    [qsTr("Pull requests · read & write"), qsTr("open pull requests for finished work")],
                    [qsTr("Metadata · read"), qsTr("list those repositories")]
                ]
                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 8
                    Rectangle { width: 5; height: 5; radius: 2.5; color: Ui.accent; Layout.alignment: Qt.AlignTop; Layout.topMargin: 6 }
                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        font.pixelSize: Ui.fontSmall + 1
                        textFormat: Text.StyledText
                        color: Ui.muted
                        text: "<b><font color='" + Ui.strong + "'>" + modelData[0] + "</font></b> — " + modelData[1]
                    }
                }
            }
            RowLayout {
                spacing: 8
                PrimaryButton {
                    visible: git.ghAuth === "app"
                    text: qsTr("Create app on GitHub")
                    trailingIcon: "external-link"
                    onClicked: { backend.connectGitHub(ghName.text.trim()); git.resetGitHubForm() }
                }
                PrimaryButton {
                    visible: git.ghAuth === "pat"
                    text: qsTr("Open GitHub token page")
                    trailingIcon: "external-link"
                    onClicked: backend.openLink("https://github.com/settings/personal-access-tokens/new")
                }
                PrimaryButton { visible: git.ghAuth === "pat"; text: qsTr("I have a token"); quiet: true; onClicked: { git.ghStep = 3; ghToken.forceActiveFocus() } }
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
                    onAccepted: if (text.trim()) git.connectGitHubToken()
                }
                PrimaryButton { text: qsTr("Connect"); busy: git.busy; enabled: ghToken.text.trim() !== ""; onClicked: git.connectGitHubToken() }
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
                    onConfirmed: backend.request("DELETE", "/connections/" + modelData.id, null, (e) => { git.err = e || ""; backend.loadConnections() })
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
                    ["write_repository", qsTr("push the agents' branches when you say so")]
                ]
                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 10
                    Text { textFormat: Text.PlainText; text: modelData[0]; color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.family: modelData[0].indexOf("_") > 0 ? Ui.mono : Qt.application.font.family; Layout.preferredWidth: 130 }
                    Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: modelData[1]; color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap }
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
        backend.request("POST", "/connections/gitlab", { base_url: glSelfHosted ? glUrl.text.trim() : "https://gitlab.com", token: glToken.text.trim() }, (e, c) => {
            busy = false
            if (e) { err = e; return }
            glToken.text = ""
            glStep = 1
            backend.loadConnections()
        })
    }
}
