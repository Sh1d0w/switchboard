import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Settings: a panel with its sections listed on the left and the open one on the right,
// each with its own scroll. The sections keep their numbers (openTab(i) from elsewhere):
// 0 Models, 1 Connections, 2 Usage, 3 Server, 4 Machines, 5 Chat, 6 Backups, 7 Web search,
// 8 Export, 9 Notifications, 10 Docker & devices, 11 Operator, 12 Security.
// Every page stays made while the panel is, so what's typed in one survives a visit to
// another; a page loads what it shows when it's opened.
Popup {
    id: dlg
    property int tab: 0
    // the sections in the order the list shows them, under their group's name
    readonly property var sections: [
        { group: qsTr("Agents") },
        { key: 0, icon: "bot", name: qsTr("Models"), blurb: qsTr("Model providers, the models agents use, the advisor and memory search.") },
        { key: 1, icon: "plug", name: qsTr("Connections"), blurb: qsTr("Git hosts, outside tools, and which repositories projects may use.") },
        { key: 11, icon: "headset", name: qsTr("Operator"), visible: backend.operatorSupported, blurb: qsTr("The server's own assistant: its model, its daily cap, and what it may propose.") },
        { key: 7, icon: "globe", name: qsTr("Web search"), visible: backend.ownerSurface, blurb: qsTr("How agents search the web. Only the search words leave this server.") },
        { key: 5, icon: "messages-square", name: qsTr("Chat"), blurb: qsTr("How chats look, and how long archived ones are kept.") },
        { key: 9, icon: "bell", name: qsTr("Notifications"), blurb: qsTr("How agents reach you when you're not looking: a notification, a chime, or nothing.") },
        { group: qsTr("Server") },
        { key: 3, icon: "server", name: qsTr("Server"), blurb: qsTr("The server this app works with, and its version.") },
        // (a server without device auth — an older one's /whoami has no security object — has no
        //  Security section to show: the pane would claim a mode and a grace that don't exist)
        { key: 12, icon: "shield-check", name: qsTr("Security"), visible: backend.securityMode !== "" && backend.securityMode !== "none", blurb: qsTr("The devices paired with this server, the recent confirmations, the machine tokens, the vault key and the audit log.") },
        { key: 4, icon: "cpu", name: qsTr("Machines"), visible: backend.ownerSurface, blurb: qsTr("The computers chats run on.") },
        { key: 10, icon: "container", name: qsTr("Docker & devices"), visible: backend.resourcesSupported && backend.ownerSurface, blurb: qsTr("What machines set up ahead for agents' Docker, Android devices and browser, and what it takes on each.") },
        { key: 6, icon: "cloud-upload", name: qsTr("Backups"), visible: backend.ownerSurface, blurb: qsTr("Encrypted backups of everything on this server, to storage you own.") },
        { key: 2, icon: "gauge", name: qsTr("Usage"), blurb: qsTr("Tokens and cost over time, by account, model and project, and how much of a Claude plan is used.") },
        { key: 8, icon: "download", name: qsTr("Export"), visible: backend.ownerSurface, blurb: qsTr("Chats as JSON Lines in a zip, to look into what a model did.") }
    ]
    readonly property var current: sections.find(s => s.key === tab) || sections[1]

    // what a page loads when it's opened
    function loadTab(i) {
        tab = i
        modelsPane.err = usagePane.err = serverPane.err = chatPane.err = exportPane.err = "" // (an old error isn't news)
        if (i === 0) { backend.reloadModels(true); modelsPane.loadMemSearch(); modelsPane.loadAdvisor() }
        if (i === 1) connectionsPane.loadPolicy() // (the repository policy)
        if (i === 2) usagePane.load()
        if (i === 3) backend.loadServer()
        if (i === 5) chatPane.loadRetention()
        if (i === 7) webSearchPane.load()
        if (i === 8) exportPane.load()
        if (i === 11) { backend.loadOperatorSettings(); backend.reloadModels() } // (today's use moves)
        if (i === 12) backend.loadSecurityData() // (the devices, confirmations and audit move)
    }
    function openTab(i) { backend.loadConnections(); loadTab(i); open() }
    // (the Security pane's pairing code leaves with the panel: a live credential isn't left
    //  showing after the user has moved on; the pane also clears it when its tab closes)
    onAboutToHide: securityPane.clearSecrets()
    // Machines, with a machine's sheet open on a tab (a resource notice's Open)
    function openMachine(id, which) { openTab(4); machinesPane.showMachine(id, which) }
    // a section opened on one of its parts (Connections: "git", "tools", "repos")
    function openPart(i, part) { if (i === 1) connectionsPane.part = part; openTab(i) }

    anchors.centerIn: Overlay.overlay
    width: Math.min(980, (parent ? parent.width : 1000) - 80)
    height: Math.min(740, (parent ? parent.height : 800) - 80)
    // narrow: the list shows only its icons
    readonly property bool compact: width < 780
    modal: true
    focus: true // (Esc reaches it at once)
    padding: 0
    closePolicy: Popup.CloseOnEscape
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.5) }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
        NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: Ui.slow; easing.type: Easing.OutCubic }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
    background: Rectangle { color: Ui.raised; radius: Math.max(Ui.radius, 10); border.color: Ui.line }

    contentItem: RowLayout {
        spacing: 0

        // ===== the sections =====
        PanelNav {
            Layout.fillHeight: true
            Layout.preferredWidth: implicitWidth
            Behavior on Layout.preferredWidth { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
            sections: dlg.sections
            current: dlg.tab
            compact: dlg.compact
            onPicked: (k) => dlg.loadTab(k)
            Icon { visible: dlg.compact; Layout.alignment: Qt.AlignHCenter; Layout.fillWidth: true; name: "settings"; size: 18; color: Ui.strong; fillMode: Image.Pad }
            Text {
                visible: !dlg.compact
                textFormat: Text.PlainText
                text: qsTr("Settings")
                color: Ui.strong
                font.pixelSize: Ui.fontLarge + 1
                font.weight: Font.DemiBold
            }
            footer: Text { // this app's version, out of the way
                visible: !dlg.compact
                Layout.leftMargin: 10
                textFormat: Text.PlainText
                text: qsTr("Switchboard %1").arg(backend.appVersion)
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
                elide: Text.ElideRight
                Layout.fillWidth: true
            }
        }

        // ===== the open section =====
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            RowLayout { // its name, what it's for, and the way out
                Layout.fillWidth: true
                Layout.leftMargin: 32
                Layout.rightMargin: 14
                Layout.topMargin: 16
                Layout.bottomMargin: 14
                spacing: 12
                RowLayout { // (the intro is a help icon: the page says what it is)
                    Layout.fillWidth: true
                    Layout.topMargin: 8
                    spacing: 8
                    Text {
                        textFormat: Text.PlainText
                        text: dlg.current.name
                        color: Ui.strong
                        font.pixelSize: Ui.fontTitle
                        font.weight: Font.DemiBold
                    }
                    InfoTip { objectName: "settingsBlurb"; visible: text !== ""; text: dlg.current.blurb || "" }
                    Item { Layout.fillWidth: true }
                }
                CloseButton {
                    objectName: "settingsClose"
                    Layout.alignment: Qt.AlignTop
                    onClicked: dlg.close()
                }
            }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                PanelPage {
                    id: modelsPage
                    current: dlg.tab === 0
                    ModelsPane { id: modelsPane; Layout.fillWidth: true; active: dlg.opened && dlg.tab === 0; onAddRequested: Qt.callLater(modelsPage.scrollToEnd) }
                }
                PanelPage {
                    current: dlg.tab === 1
                    ConnectionsPane { id: connectionsPane; objectName: "connectionsPane"; Layout.fillWidth: true }
                }
                PanelPage {
                    current: dlg.tab === 2
                    UsagePane { id: usagePane; Layout.fillWidth: true; onShowModels: dlg.loadTab(0) }
                }
                PanelPage {
                    current: dlg.tab === 3
                    ServerPane { id: serverPane; Layout.fillWidth: true }
                }
                PanelPage {
                    id: machinesPage
                    current: dlg.tab === 4
                    MachinesPane {
                        id: machinesPane
                        Layout.fillWidth: true
                        // the setup's progress comes into view as it starts
                        onSettingUpChanged: if (settingUp) Qt.callLater(machinesPage.scrollToEnd)
                    }
                }
                PanelPage {
                    current: dlg.tab === 5
                    ChatSettingsPane { id: chatPane; Layout.fillWidth: true }
                }
                PanelPage {
                    current: dlg.tab === 6
                    BackupsPane { Layout.fillWidth: true }
                }
                PanelPage {
                    current: dlg.tab === 7
                    WebSearchPane { id: webSearchPane; Layout.fillWidth: true }
                }
                PanelPage {
                    current: dlg.tab === 8
                    ExportPane { id: exportPane; objectName: "exportPane"; Layout.fillWidth: true }
                }
                PanelPage {
                    current: dlg.tab === 9
                    NotificationsPane { objectName: "notificationsPane"; Layout.fillWidth: true }
                }
                PanelPage {
                    current: dlg.tab === 10
                    ResourcesPane { Layout.fillWidth: true; active: dlg.opened && dlg.tab === 10 }
                }
                PanelPage {
                    current: dlg.tab === 11
                    Loader { // (made only for a server with Operator)
                        Layout.fillWidth: true
                        active: backend.operatorSupported
                        visible: active
                        sourceComponent: Component { OperatorPane { objectName: "operatorPane" } }
                    }
                }
                PanelPage {
                    current: dlg.tab === 12
                    SecurityPane { id: securityPane; Layout.fillWidth: true }
                }
            }
        }
    }
}
