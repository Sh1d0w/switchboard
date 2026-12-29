import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Settings: a main-area page with its sections listed on the left and the open one on the
// right, each with its own scroll. The sections keep their numbers (openTab(i) from elsewhere):
// 0 Models, 1 Connections, 2 Usage, 3 Server, 4 Machines, 5 Chat, 6 Backups, 7 Web search,
// 8 Export, 9 Notifications, 10 Docker & devices, 11 Operator, 12 Security, 13 Archived chats.
// Every page stays made while the page is, so what's typed in one survives a visit to
// another; a page loads what it shows when it's opened. Main shows it over the current
// view (win.over); leaving returns to the view underneath.
FocusScope {
    id: dlg
    visible: false
    readonly property bool opened: visible
    signal showRequested()
    signal leaveRequested()
    focus: true
    property bool blockedHint: false // (a blocked window shows over Settings only for its address)
    readonly property bool held: securityPane.pairing // (a live pairing code: Esc asks once)
    property bool escArmed: false
    Timer { id: disarmEsc; interval: 4000; onTriggered: dlg.escArmed = false }
    function focusRail() { dlg.forceActiveFocus(); nav.forceActiveFocus() }
    property var focusBeforeModal: null // (restored when the last modal over the page closes)
    Connections {
        target: Ui
        function onOpenModalsChanged() {
            if (!dlg.visible) return
            if (Ui.modals > 0) {
                const f = dlg.Window.activeFocusItem
                for (let p = f; p; p = p.parent)
                    if (p === dlg) { dlg.focusBeforeModal = f; break }
            } else {
                const f = dlg.focusBeforeModal; dlg.focusBeforeModal = null
                Qt.callLater(() => {
                    if (f && f.visible) { f.forceActiveFocus(); return }
                    const cur = dlg.Window.activeFocusItem
                    for (let p = cur; p; p = p.parent)
                        if (p === dlg) return // (already inside the page)
                    dlg.focusRail()
                })
            }
        }
    }
    function open() { if (!visible) showRequested() }
    function close() { if (visible) leaveRequested() }
    function pressEscape() {
        if (held && !escArmed) { escArmed = true; disarmEsc.restart(); return }
        Qt.callLater(close) // (hiding inside the key event crashes key delivery)
    }
    // (the ring shows for the keyboard, not for a click; Esc belongs to a
    //  focused control's own handler first, and leaves the page only if it doesn't take it)
    Keys.onShortcutOverride: (e) => { if ([Qt.Key_Tab, Qt.Key_Backtab, Qt.Key_Up, Qt.Key_Down].includes(e.key)) Ui.keyFocus = true; e.accepted = false }
    Item {
        anchors.fill: parent
        z: 1000
        PointHandler { onActiveChanged: if (active) Ui.keyFocus = false }
    }
    Keys.onEscapePressed: (e) => { e.accepted = true; if (!e.isAutoRepeat) pressEscape() }
    property int tab: 0
    // the sections in the order the list shows them, under their group's name
    readonly property var sections: [
        { group: qsTr("Agents") },
        { key: 0, icon: "bot", name: qsTr("Models"), blurb: qsTr("Model providers, the models agents use, and memory search.") },
        { key: 1, icon: "plug", name: qsTr("Connections"), blurb: qsTr("Git hosts, outside tools, and which repositories projects may use.") },
        { key: 11, icon: "headset", name: qsTr("Operator"), visible: backend.operatorSupported, blurb: qsTr("The server's own assistant: its model, its daily cap, and what it may propose.") },
        { key: 7, icon: "globe", name: qsTr("Web search"), visible: backend.ownerSurface, blurb: qsTr("How agents search the web. Only the search words leave this server.") },
        { key: 5, icon: "messages-square", name: qsTr("Chat"), blurb: qsTr("How chats and the window look.") },
        { key: 13, icon: "archive", name: qsTr("Archived chats"), blurb: qsTr("Every project's: find one to read or bring back, and clear out old ones.") },
        { key: 9, icon: "bell", name: qsTr("Notifications"), blurb: qsTr("How agents reach you when you're not looking: a notification, a chime, or nothing.") },
        { group: qsTr("Server") },
        { key: 3, icon: "server", name: qsTr("Server"), blurb: qsTr("The server this app works with, and its version.") },
        // (a server without device auth — an older one's /whoami has no security object — has no
        //  Security section to show: the pane would claim a mode that doesn't exist)
        { key: 12, icon: "shield-check", name: qsTr("Security"), visible: backend.securityMode !== "" && backend.securityMode !== "none", blurb: qsTr("Paired devices, confirmations, machine tokens, the vault key and the audit log.") },
        { key: 4, icon: "cpu", name: qsTr("Machines"), visible: backend.ownerSurface, blurb: qsTr("The computers chats run on.") },
        { key: 10, icon: "container", name: qsTr("Docker & devices"), visible: backend.resourcesSupported && backend.ownerSurface, blurb: qsTr("What machines set up ahead for agents, and the room it takes on each.") },
        { key: 6, icon: "cloud-upload", name: qsTr("Backups"), visible: backend.ownerSurface, blurb: qsTr("Encrypted backups of everything on this server, to storage you own.") },
        { key: 2, icon: "gauge", name: qsTr("Usage"), blurb: qsTr("Tokens and cost by account, model and project, and how much of a Claude plan is used.") },
        { key: 8, icon: "download", name: qsTr("Export"), visible: backend.ownerSurface, blurb: backend.exportTrainingSupported
            ? qsTr("Chats as JSON Lines in a zip, to look into what a model did — and a training dataset from the same chats.")
            : qsTr("Chats as JSON Lines in a zip, to look into what a model did.") }
    ]
    readonly property var current: sections.find(s => s.key === tab) || sections[1]

    // what a page loads when it's opened
    function loadTab(i) {
        tab = i
        modelsPane.err = usagePane.err = serverPane.err = exportPane.err = "" // (an old error isn't news)
        if (i === 0) { backend.reloadModels(true); modelsPane.loadMemSearch(); modelsPane.loadAdvisor() }
        if (i === 1) connectionsPane.loadPolicy() // (the repository policy)
        if (i === 2) usagePane.load()
        if (i === 3) backend.loadServer()
        if (i === 7) webSearchPane.load()
        if (i === 8) exportPane.load()
        if (i === 11) { backend.loadOperatorSettings(); backend.reloadModels() } // (today's use moves)
        if (i === 13) archivedPane.load()
        if (i === 12) backend.loadSecurityData() // (the devices, confirmations and audit move)
    }
    function openTab(i) {
        backend.loadConnections(); loadTab(i); open()
        // (the focused control may belong to the section just left: focus doesn't
        //  follow a hidden item, so hand it back to the rail)
        Qt.callLater(() => {
            for (let p = dlg.Window.activeFocusItem; p && p !== dlg; p = p.parent)
                if (!p.visible) { nav.forceActiveFocus(); return }
        })
    }
    function takeFocus() {
        if (!dlg.visible || Ui.modals > 0) return
        const f = dlg.Window.activeFocusItem
        for (let p = f; p; p = p.parent)
            if (p === dlg) return // (already inside: a deep link may have focused a control)
        dlg.focusRail()
    }
    onVisibleChanged: {
        if (visible) Qt.callLater(dlg.takeFocus)
        else {
            escArmed = false
            // (the Security pane's pairing code leaves with the page: a live credential
            //  isn't left showing after the user has moved on; the pane also clears it
            //  when its tab closes)
            securityPane.clearSecrets()
        }
    }
    // what the arrows, Page Up and Page Down, Home and End scroll: the scroll view the
    // focus is in, else the largest visible one (the current section's page)
    function scroller() {
        const usable = (c) => c.visible && c.originY !== undefined && c.contentY !== undefined && c.height > 0 && c.contentHeight > c.height + 1
        for (let p = dlg.Window.activeFocusItem; p; p = p.parent)
            if (usable(p)) return p
        let best = null
        const look = (item) => {
            for (const c of item.children) {
                if (usable(c) && (!best || c.width * c.height > best.width * best.height)) best = c
                look(c)
            }
        }
        look(dlg)
        return best
    }
    Keys.onPressed: (e) => {
        const f = dlg.scroller(), page = f ? f.height - 40 : 0
        const by = { [Qt.Key_Down]: 60, [Qt.Key_Up]: -60, [Qt.Key_PageDown]: page, [Qt.Key_PageUp]: -page, [Qt.Key_Home]: -Infinity, [Qt.Key_End]: Infinity }[e.key]
        if (!f || by === undefined || e.modifiers & ~Qt.KeypadModifier) { e.accepted = false; return }
        f.contentY = Math.max(f.originY, Math.min(f.contentY + by, f.originY + f.contentHeight - f.height))
    }
    // Machines, with a machine's sheet open on a tab (a resource notice's Open)
    function openMachine(id, which) { openTab(4); machinesPane.showMachine(id, which) }
    // Archived chats, a project's only ("" every project's)
    function openArchived(projectId) { archivedPane.project = projectId; openTab(13) }
    // a section opened on one of its parts (Connections: "git", "tools", "repos")
    function openPart(i, part) { if (i === 1) connectionsPane.part = part; openTab(i) }

    Rectangle { anchors.fill: parent; color: Ui.bg }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // ===== the sections =====
        PanelNav {
            id: nav
            Layout.fillHeight: true
            Layout.preferredWidth: implicitWidth
            Behavior on Layout.preferredWidth { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
            sections: dlg.sections
            current: dlg.tab
            onPicked: (k) => dlg.loadTab(k)
            footer: ColumnLayout {
                spacing: 4
                Text {
                    visible: dlg.escArmed
                    Layout.leftMargin: 10
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: qsTr("A pairing code is showing. Press Esc again to leave without it.")
                    color: Ui.warn
                    font.pixelSize: Ui.fontSmall
                }
                Text {
                    visible: dlg.blockedHint
                    Layout.leftMargin: 10
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: qsTr("This device isn't paired. Esc goes back to pairing.")
                    color: Ui.warn
                    font.pixelSize: Ui.fontSmall
                }
                Text { // this app's version, out of the way
                    Layout.leftMargin: 10
                    textFormat: Text.PlainText
                    text: qsTr("Switchboard %1").arg(backend.appVersion)
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }
        }

        // ===== the open section =====
        // (on a wide window the column keeps the 746 px measure, left-aligned)
        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0 // (a narrow window compresses the panes, it doesn't overflow)
            Layout.maximumWidth: 746
            Layout.fillHeight: true
            spacing: 0

            RowLayout { // its name, and what it's for in a line under it
                Layout.fillWidth: true
                Layout.leftMargin: 20
                Layout.rightMargin: 20
                Layout.topMargin: 20
                spacing: 8
                Text {
                    objectName: "settingsSection"
                    textFormat: Text.PlainText
                    text: dlg.current.name
                    color: Ui.strong
                    font.pixelSize: Ui.fontLarge
                    font.weight: Font.DemiBold
                }
                Item { Layout.fillWidth: true }
            }
            Text {
                objectName: "settingsBlurb"
                Layout.fillWidth: true
                Layout.leftMargin: 20
                Layout.rightMargin: 20
                Layout.topMargin: 4
                visible: text !== ""
                textFormat: Text.PlainText
                elide: Text.ElideRight
                text: dlg.current.blurb || ""
                color: Ui.muted
                font.pixelSize: Ui.fontBody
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
                    ChatSettingsPane { Layout.fillWidth: true }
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
                ArchivedPane { // (its own scroll: its list can be long)
                    id: archivedPane
                    objectName: "archivedPane"
                    anchors.fill: parent
                    visible: dlg.tab === 13
                    active: dlg.opened && dlg.tab === 13
                    onOpened: dlg.close()
                }
            }
        }
    }
}
