import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Settings → Git: connect GitHub (a private GitHub App) or GitLab (an access token), with a
// guided setup that explains each step and advances by itself as the connection appears.
ColumnLayout {
    id: git
    spacing: 14

    property string provider: "github"
    readonly property var github: backend.connections.find(c => c.kind === "github")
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
    onGithubChanged: countRepos(github)
    Component.onCompleted: { countRepos(github); gitlabs.forEach(countRepos) }

    // Re-check when the window regains focus: the user finishes GitHub steps in the browser.
    Connections {
        target: Qt.application
        function onStateChanged() { if (Qt.application.state === Qt.ApplicationActive) backend.loadConnections() }
    }

    // ---- intro + trust note ----
    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        text: qsTr("Connect a Git host to pick repositories for your projects from a list. Switchboard clones them on this computer and hands each chat its own copy.")
        color: Ui.text
        font.pixelSize: Ui.fontBody
        wrapMode: Text.Wrap
        lineHeight: 1.15
    }
    Rectangle {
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
            Icon { Layout.alignment: Qt.AlignVCenter; name: "shield-check"; size: 16; color: Ui.ok }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("Credentials stay on this computer. Agents never see them: their containers get only the repository files, and their branches are pushed by Switchboard.")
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
                { key: "github", name: "GitHub", badge: "GH", tint: "#24292f",
                  status: git.github ? (git.github.ready ? qsTr("Connected · %1").arg(git.github.account) : qsTr("Finish setup")) : qsTr("Not connected") },
                { key: "gitlab", name: "GitLab", badge: "GL", tint: "#fc6d26",
                  status: git.gitlabs.length ? qsTr("Connected · %1").arg(git.gitlabs.map(c => c.account).join(", ")) : qsTr("Not connected") }
            ]
            delegate: Rectangle {
                required property var modelData
                readonly property bool sel: git.provider === modelData.key
                Layout.fillWidth: true
                implicitHeight: 64
                radius: Math.max(Ui.radius, 12)
                color: sel ? Ui.surface : pHover.hovered ? Qt.rgba(Ui.surface.r, Ui.surface.g, Ui.surface.b, 0.6) : "transparent"
                border.color: sel ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.7) : Ui.line
                border.width: sel ? 1.5 : 1
                Behavior on color { ColorAnimation { duration: Ui.fast } }
                Behavior on border.color { ColorAnimation { duration: Ui.fast } }
                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 12
                    Rectangle {
                        implicitWidth: 38; implicitHeight: 38; radius: 10
                        color: modelData.tint
                        Text { textFormat: Text.PlainText; anchors.centerIn: parent; text: modelData.badge; color: "white"; font.pixelSize: 13; font.bold: true }
                    }
                    Column {
                        Layout.fillWidth: true
                        spacing: 3
                        Text { textFormat: Text.PlainText; text: modelData.name; color: Ui.strong; font.pixelSize: Ui.fontBody + 1; font.weight: Font.DemiBold }
                        Row {
                            spacing: 6
                            Rectangle {
                                width: 7; height: 7; radius: 3.5
                                anchors.verticalCenter: parent.verticalCenter
                                color: modelData.status.startsWith(qsTr("Connected")) ? Ui.ok : modelData.status === qsTr("Finish setup") ? Ui.warn : Ui.muted
                            }
                            Text { textFormat: Text.PlainText; text: modelData.status; color: Ui.muted; font.pixelSize: Ui.fontSmall; elide: Text.ElideRight; width: Math.min(implicitWidth, 200) }
                        }
                    }
                }
                HoverHandler { id: pHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: { git.provider = modelData.key; git.err = "" } }
            }
        }
    }

    // ================= GitHub =================
    ColumnLayout {
        visible: git.provider === "github"
        Layout.fillWidth: true
        spacing: 0
        StepItem {
            Layout.fillWidth: true
            number: 1
            title: qsTr("Create your private Switchboard app")
            summary: qsTr("App created on your GitHub account.")
            state_: git.github ? 2 : 1
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Ui.text
                font.pixelSize: Ui.fontSmall + 1
                lineHeight: 1.2
                text: qsTr("Your browser opens GitHub with a ready-made app. Confirm its name and you're done. The app belongs to your account, is private, has no webhooks, and asks only for:")
            }
            Repeater {
                model: [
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
            PrimaryButton { text: qsTr("Create app on GitHub"); trailingIcon: "external-link"; onClicked: backend.connectGitHub() }
        }
        StepItem {
            Layout.fillWidth: true
            number: 2
            title: qsTr("Choose which repositories it can use")
            summary: git.repoCounts[git.github ? git.github.id : ""] > 0
                     ? qsTr("Installed. %n repositories available.", "", git.repoCounts[git.github.id]) : qsTr("Installed.")
            state_: !git.github ? 0 : git.github.ready ? 2 : 1
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Ui.text
                font.pixelSize: Ui.fontSmall + 1
                lineHeight: 1.2
                text: qsTr("On GitHub, install the app on your account or an organisation and pick all repositories or just the ones Switchboard should see. You can change this any time; Switchboard notices when you come back.")
            }
            RowLayout {
                spacing: 8
                PrimaryButton { text: qsTr("Choose repositories on GitHub"); trailingIcon: "external-link"; onClicked: backend.openLink(git.github.detail) }
                PrimaryButton { text: qsTr("I've done it"); quiet: true; onClicked: backend.loadConnections() }
            }
        }
        StepItem {
            Layout.fillWidth: true
            number: 3
            last: true
            title: qsTr("Use it in a project")
            state_: git.github && git.github.ready ? 1 : 0
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Ui.text
                font.pixelSize: Ui.fontSmall + 1
                text: qsTr("Open a project's settings (Ctrl+,) and choose “Add repository”. Your GitHub repositories appear there. Agents push and open pull requests only when you ask in your message, or after you approve.")
            }
            RowLayout {
                spacing: 8
                PrimaryButton { text: qsTr("Manage repositories"); trailingIcon: "external-link"; quiet: true; onClicked: backend.openLink(git.github.detail) }
                ConfirmButton {
                    text: qsTr("Disconnect")
                    confirmText: qsTr("Click again to disconnect")
                    onConfirmed: {
                        const appPage = git.github.settings
                        backend.request("DELETE", "/connections/" + git.github.id, null, (e) => {
                            git.err = e || ""
                            backend.loadConnections()
                            if (!e) backend.openLink(appPage) // the app itself is deleted on GitHub
                        })
                    }
                }
            }
        }
    }

    // ================= GitLab =================
    ColumnLayout {
        visible: git.provider === "gitlab"
        Layout.fillWidth: true
        spacing: 10

        // connected accounts
        Repeater {
            model: git.gitlabs
            delegate: Rectangle {
                required property var modelData
                Component.onCompleted: git.countRepos(modelData)
                Layout.fillWidth: true
                implicitHeight: 52
                radius: Math.max(Ui.radius, 10)
                color: Ui.surface
                border.color: Ui.line
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 8
                    spacing: 10
                    Rectangle { width: 8; height: 8; radius: 4; color: Ui.ok }
                    Column {
                        Layout.fillWidth: true
                        Text { textFormat: Text.PlainText; text: "@" + modelData.account; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                        Text {
                            textFormat: Text.PlainText
                            text: modelData.base_url + (git.repoCounts[modelData.id] >= 0 ? "  ·  " + (git.repoCounts[modelData.id] === 1 ? qsTr("1 repository") : qsTr("%1 repositories").arg(git.repoCounts[modelData.id])) : "")
                            color: Ui.muted; font.pixelSize: Ui.fontSmall
                        }
                    }
                    ConfirmButton {
                        text: qsTr("Disconnect")
                        confirmText: qsTr("Click again")
                        implicitHeight: 28
                        onConfirmed: backend.request("DELETE", "/connections/" + modelData.id, null, (e) => { git.err = e || ""; backend.loadConnections() })
                    }
                }
            }
        }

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

    Rectangle {
        visible: git.err !== ""
        Layout.fillWidth: true
        implicitHeight: errText.implicitHeight + 16
        radius: Ui.smallRadius
        color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.08)
        border.color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.4)
        Text { textFormat: Text.PlainText; id: errText; x: 12; y: 8; width: parent.width - 24; text: git.err; color: Ui.bad; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap }
    }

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
