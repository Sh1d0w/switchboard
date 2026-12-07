import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1320
    height: 860
    minimumWidth: 900
    minimumHeight: 560
    visible: true
    title: backend.project.name ? backend.project.name + " — Switchboard" : "Switchboard"
    color: Ui.bg

    Material.theme: Material.Dark
    Material.accent: theme.accent
    Material.background: Ui.raised
    Material.foreground: Ui.strong
    Material.roundedScale: theme.radius

    readonly property bool artifactOpen: backend.artifact.id !== undefined
    // The Dashboard page: an overview across projects, standing in place of the chat while it
    // shows (the sidebar entry or Ctrl+Shift+H). The app opens on it; picking a chat, or
    // switching projects, leaves it (it is a view over the work, not a chat of its own), but
    // the chat the app opens by itself at start doesn't (backend.autoSelecting).
    property bool dashboardOpen: true
    property string shownProject: "" // the project last shown, to tell a switch from a refresh
    function toggleDashboard() { dashboardOpen = !dashboardOpen }
    // (the page takes the focus while it shows; hand it back when it closes, or the keyboard
    //  lands on a hidden item and typing goes nowhere until the chat is clicked)
    onDashboardOpenChanged: if (!dashboardOpen) Qt.callLater(() => { if (chat.visible) chat.composer.forceActiveFocus() })
    // The side panel. An artifact opens in the large view (artifactViewer) and is open only
    // while that view shows it: every way of closing the panel or leaving the tab closes it too.
    property bool inspectorOpen: false
    property string shownArtifact: "" // the artifact the large view last opened (the reopen guard below)
    function closeInspector() { backend.closeArtifact(); inspectorOpen = false }
    function toggleInspector() { if (inspectorOpen) closeInspector(); else inspectorOpen = true }
    // The projects sidebar, hidden or shown (Ctrl+Shift+B) as the user last left it
    property bool sidebarOpen: String(backend.pref("layout/sidebarOpen", true)) !== "false" // (QSettings may hand back text)
    readonly property int sidebarWidth: 264
    function toggleSidebar() { sidebarOpen = !sidebarOpen; backend.setPref("layout/sidebarOpen", sidebarOpen) }
    // The side panel's width: the user's, once they dragged its edge (0: a share of the window).
    // Kept between the panel's own minimum and what leaves the chat room, whatever the window does.
    property real inspectorWidthPref: Math.max(0, Number(backend.pref("layout/inspectorWidth", 0)) || 0)
    readonly property int inspectorMin: 360 // (its tabs still fit)
    readonly property real inspectorMax: Math.max(inspectorMin, width - (sidebarOpen ? sidebarWidth : 0) - 400)
    readonly property real inspectorWidth: inspectorWidthPref > 0 ? Math.max(inspectorMin, Math.min(inspectorWidthPref, inspectorMax))
                                                                  : Math.min(560, width * 0.4)
    function resizeInspector(w) { inspectorWidthPref = Math.round(Math.max(inspectorMin, Math.min(w, inspectorMax))) }
    // start a message in the open chat (a skill's /name), ready for the user to finish and send
    // Starts a message with text (a skill's "/name "), keeping what the user had written: it
    // follows as the skill's words (a skill already there gives way). toMain: in the project's
    // chat, opened first if another (or none) is open.
    property string pendingCompose: ""
    function compose(text, toMain) {
        if (toMain && (backend.threadId === "" || (backend.thread.parent_id || "") !== "")) {
            pendingCompose = text
            backend.openMain()
            return
        }
        if (backend.threadId === "" || chat.sendQueued) return
        dashboardOpen = false // (the text goes to the chat's composer: the chat must show)
        const draft = chat.composer.text.replace(/^\s*\/[a-z0-9-]*\s*/, "")
        chat.composer.text = text + draft
        chat.composer.cursorPosition = chat.composer.length
        chat.composer.forceActiveFocus()
    }
    // a tab of the side panel (a dock pill, its shortcut): opened there, or closed when it shows.
    // The coordinator has no Changes: its shortcut says why instead.
    function inspect(tab) {
        if (tab === "changes" && inspector.lean) {
            // (the toast speaks of the chat: not over the Dashboard or a dialog, where the
            //  shortcut does nothing else either)
            if (win.dashboardOpen || win.popupOpen) return
            toast.show(qsTr("The coordinator doesn't change code itself. Open one of its agents to see what it changed."))
            return
        }
        if (inspectorOpen && inspector.shownTab === tab) closeInspector()
        else { inspector.tab = tab; inspectorOpen = true }
    }
    Connections {
        target: backend
        function onArtifactChanged() {
            // Opened from the chat, the side panel, the browser or a link: always the large view.
            // A click stamps userOpen on the artifact (Backend::openArtifact), so a click made
            // while the view is dismissing still shows; a server-side refresh of the artifact
            // being shown or dismissed does not re-open it (Popup.opened is false for the whole
            // exit transition, so guarding on it would undo a dismissal and swallow its close).
            if (!win.artifactOpen)
                return
            const id = backend.artifact.id
            if (backend.artifact.userOpen === true) {
                win.shownArtifact = id
                artifactViewer.open()
                return
            }
            if (win.shownArtifact === id && (artifactViewer.opened || artifactViewer.visible))
                return
            win.shownArtifact = id
            artifactViewer.open()
        }
    }
    Connections { // a file:line chip on a review comment: the Changes panel opens there
        target: Review
        function onRevealRequested() { // (the coordinator has none: the reveal is dropped, not left for the next chat)
            if (inspector.lean) { Review.pendingReveal = null; return }
            inspector.tab = "changes"; win.inspectorOpen = true
        }
    }
    readonly property bool needsProvider: backend.connected && backend.providers.length === 0
    readonly property bool needsProject: backend.connected && backend.providers.length > 0 && backend.projects.length === 0

    function cycleThread(step) {
        // every chat visible in the sidebar: project chats, agents and opened archives
        const ts = backend.threads.filter(r => r.threadId && (r.rowType === "project" || r.rowType === "agent" || r.rowType === "archived"))
        if (!ts.length) return
        const i = ts.findIndex(r => r.threadId === backend.threadId)
        backend.selectThread(ts[(i + step + ts.length) % ts.length].threadId)
    }

    Shortcut { sequence: "F1"; context: Qt.ApplicationShortcut; onActivated: help.toggle() }
    Shortcut { sequence: "Ctrl+/"; context: Qt.ApplicationShortcut; onActivated: help.toggle() }
    Shortcut { sequence: "Ctrl+Q"; context: Qt.ApplicationShortcut; onActivated: Qt.quit() }
    Shortcut { sequence: "Ctrl+K"; context: Qt.ApplicationShortcut; enabled: backend.threadId !== ""; onActivated: picker.open() }
    Shortcut { sequence: "Ctrl+N"; context: Qt.ApplicationShortcut; enabled: !automations.opened && !projectDlg.opened; onActivated: projectDlg.openFor(false) }
    Shortcut { sequence: "Ctrl+Shift+T"; context: Qt.ApplicationShortcut; onActivated: automations.opened ? automations.pressEscape() : automations.open() }
    Shortcut { sequence: "Ctrl+Shift+H"; context: Qt.ApplicationShortcut; onActivated: win.toggleDashboard() }
    Shortcut { sequence: "Ctrl+Shift+S"; context: Qt.ApplicationShortcut; onActivated: settings.openTab(0) }
    Shortcut { sequence: "Ctrl+."; context: Qt.ApplicationShortcut; onActivated: backend.stop(false) }
    Shortcut { sequence: "Ctrl+Shift+>"; context: Qt.ApplicationShortcut; onActivated: backend.stop(true) }
    Shortcut { sequence: "Ctrl+I"; context: Qt.ApplicationShortcut; onActivated: inbox.open() }
    Shortcut { sequence: "Ctrl+,"; context: Qt.ApplicationShortcut; enabled: backend.projectId !== "" && !projectDlg.opened; onActivated: projectDlg.openFor(true) }
    Shortcut { sequence: "Ctrl+B"; context: Qt.ApplicationShortcut; onActivated: win.toggleInspector() }
    Shortcut { sequence: "Ctrl+Shift+B"; context: Qt.ApplicationShortcut; onActivated: win.toggleSidebar() }
    Shortcut { sequence: "Ctrl+Shift+D"; context: Qt.ApplicationShortcut; onActivated: win.inspect("changes") }
    Shortcut { sequence: "Ctrl+Shift+A"; context: Qt.ApplicationShortcut; onActivated: win.inspect("artifacts") }
    Shortcut { sequence: "Ctrl+Shift+M"; context: Qt.ApplicationShortcut; onActivated: win.inspect("memory") }
    Shortcut { sequence: "Ctrl+Shift+K"; context: Qt.ApplicationShortcut; onActivated: win.inspect("skills") }
    Shortcut { sequence: "Ctrl+Shift+P"; context: Qt.ApplicationShortcut; onActivated: win.inspect("pulls") }
    Shortcut { sequence: "Ctrl+Shift+F"; context: Qt.ApplicationShortcut; enabled: backend.projectId !== ""; onActivated: artifactsBrowser.opened ? artifactsBrowser.close() : artifactsBrowser.open() }
    Shortcut { sequence: "Ctrl+Up"; context: Qt.ApplicationShortcut; onActivated: win.cycleThread(-1) }
    Shortcut { sequence: "Ctrl+Down"; context: Qt.ApplicationShortcut; onActivated: win.cycleThread(1) }
    // a dialog with its own Ctrl+S is open: the editors behind it leave the key alone
    readonly property bool saveKeyTaken: automations.opened || projectDlg.opened || memoryViewer.opened
    readonly property bool popupOpen: picker.opened || settings.opened || projectDlg.opened || inbox.opened || artifactsBrowser.opened || automations.opened || artifactViewer.opened || memoryViewer.opened || changesViewer.opened || dashboardPage.scopePopup.visible
    // (also while one animates in or out)
    readonly property bool popupShown: picker.visible || settings.visible || projectDlg.visible || inbox.visible || artifactsBrowser.visible || automations.visible || artifactViewer.visible || memoryViewer.visible || changesViewer.visible
    Shortcut {
        sequence: "Esc"
        context: Qt.ApplicationShortcut
        enabled: !win.popupOpen && !chat.skillListOpen && (help.visible || lightbox.visible || win.artifactOpen || win.dashboardOpen)
        onActivated: help.visible ? help.toggle() : lightbox.visible ? lightbox.hide() : win.artifactOpen ? backend.closeArtifact() : win.dashboardOpen = false
    }

    Connections {
        target: backend
        function onToast(message) { toast.show(message) }
        function onMessageFailed(text, error) { toast.show(qsTr("Not sent: %1").arg(error)) }
        function onThreadSelected() {
            if (backend.autoSelecting && win.pendingCompose === "")
                return // the app opened it by itself: what shows stays
            win.dashboardOpen = false // (a chat was picked, or a compose opened one: show it)
            if (win.pendingCompose !== "") { const t = win.pendingCompose; win.pendingCompose = ""; Qt.callLater(() => win.compose(t)) }
            else if (!win.popupOpen) Qt.callLater(() => chat.composer.forceActiveFocus())
        }
        function onProjectChanged() { // a different project: back to its chat (not its data refreshing)
            if (backend.projectId === win.shownProject)
                return
            win.shownProject = backend.projectId
            if (!backend.autoSelecting)
                win.dashboardOpen = false
        }
        function onThreadRequested() { if (!backend.autoSelecting) win.dashboardOpen = false } // the open chat asked for again: show it
    }

    // Right-to-left languages mirror the window; the Translator sets the
    // application's layout direction.
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            anchors.fill: parent
            // A tap in a popup also reaches the tap handlers of whatever lies under it (Qt gives
            // pointer handlers under an accepted press a passive grab, and empty popup areas
            // accept nothing): nothing here acts while a popup shows.
            enabled: !win.popupShown
            spacing: 0
            Item { // the sidebar slides under the chat's edge when hidden, keeping its own width
                objectName: "sidebarSlot"
                Layout.preferredWidth: win.sidebarOpen ? win.sidebarWidth : 0
                Layout.fillHeight: true
                clip: true
                visible: Layout.preferredWidth > 0.5
                Behavior on Layout.preferredWidth { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } }
                Sidebar {
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.right: parent.right // (mirrored: the left, still the chat's side)
                    width: win.sidebarWidth
                    onNewProject: projectDlg.openFor(false)
                    onOpenSettings: settings.openTab(0)
                    onOpenServer: settings.openTab(3)
                    onOpenBackups: settings.openTab(6)
                    onOpenInbox: inbox.open()
                    onOpenAutomations: automations.open()
                    onOpenDashboard: win.toggleDashboard()
                    dashboardOpen: win.dashboardOpen
                    onHide: win.toggleSidebar()
                }
            }
            ChatPane {
                id: chat
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: !win.dashboardOpen // the Dashboard stands in its place while it shows
                onPickModel: picker.open()
                onOpenImage: (items, index) => lightbox.show(items, index)
                onEditProject: projectDlg.openFor(true)
                openTab: win.inspectorOpen ? inspector.shownTab : ""
                onInspect: (tab) => win.inspect(tab)
                sidebarOpen: win.sidebarOpen
                onShowSidebar: win.toggleSidebar()
            }
            DashboardPage {
                id: dashboardPage
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: win.dashboardOpen
                onOpenInbox: inbox.open()
                onOpenChat: (threadId) => { win.dashboardOpen = false; backend.selectThread(threadId) }
            }
            Inspector {
                id: inspector
                onBrowseArtifacts: artifactsBrowser.open()
                onOpenMemory: (path) => memoryViewer.openFile(path)
                onNewMemoryNote: memoryViewer.newNote()
                Layout.fillHeight: true
                objectName: "inspector"
                Layout.preferredWidth: win.inspectorOpen ? win.inspectorWidth : 0
                visible: Layout.preferredWidth > 1 && !win.dashboardOpen
                // (not while its edge is dragged: the panel keeps up with the pointer)
                Behavior on Layout.preferredWidth { enabled: !inspector.resizing; NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } }
                onResizeTo: (w) => win.resizeInspector(w)
                onResizeDone: backend.setPref("layout/inspectorWidth", win.inspectorWidthPref)
                onResetWidth: { win.inspectorWidthPref = 0; backend.setPref("layout/inspectorWidth", 0) }
                onClose: win.closeInspector()
                changesExpanded: changesViewer.visible
                onExpandChanges: changesViewer.open()
                onShownTabChanged: if (shownTab !== "artifacts") backend.closeArtifact()
                lean: backend.thread.kind === "orchestrator" && !backend.thread.parent_id // (the coordinator: no Changes)
                onUseSkill: (name) => win.compose("/" + name + " ")
            }
        }

        // ---- first run ----
        Rectangle {
            anchors.fill: parent
            color: Ui.bg
            visible: opacity > 0
            opacity: (!backend.connected || win.needsProvider || win.needsProject) ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Ui.slow } }
            Column {
                anchors.centerIn: parent
                width: 460
                spacing: 16
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 56; height: 56; radius: Math.max(Ui.radius, 14)
                    color: Ui.accent
                    Icon { anchors.centerIn: parent; name: "arrow-left-right"; size: 28; color: Ui.accentText }
                }
                Text {
                    textFormat: Text.PlainText
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: !backend.connected ? qsTr("Connecting to Switchboard…") : win.needsProvider ? qsTr("Add your first model") : qsTr("Create your first project")
                    color: Ui.strong; font.pixelSize: Ui.fontTitle + 3; font.weight: Font.DemiBold
                }
                Text {
                    textFormat: Text.PlainText
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    color: Ui.muted; font.pixelSize: Ui.fontBody
                    text: !backend.connected ? (backend.error || qsTr("Waiting for switchboardd on this machine."))
                        : win.needsProvider ? qsTr("Connect a model: your own OpenAI-compatible server, or a vendor's API.")
                        : qsTr("A project holds your repositories, the bootstrap script for its containers, memory and chats.")
                }
                Spinner { anchors.horizontalCenter: parent.horizontalCenter; running: !backend.connected; size: 18 }
                PrimaryButton {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: !backend.connected
                    quiet: true
                    text: qsTr("Connect to a server…")
                    onClicked: settings.openTab(3)
                }
                PrimaryButton {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: backend.connected
                    text: win.needsProvider ? qsTr("Add a model provider") : qsTr("Create a project")
                    onClicked: win.needsProvider ? settings.openTab(0) : projectDlg.openFor(false)
                }
            }
        }

        Toast { id: toast; objectName: "toast" }
        Lightbox { id: lightbox }
        HelpOverlay { id: help }
    }

    ModelPicker { id: picker; objectName: "picker" }
    Settings { id: settings; objectName: "settings" }
    ProjectDialog { id: projectDlg; objectName: "projectDlg"; onCompose: (text) => win.compose(text, true) }
    InboxPopup { id: inbox; objectName: "inbox" }
    Connections { // an inbox item's "Sign in", a project's Open Settings: Settings → Connections → Connected tools
        target: backend
        function onSettingsRequested(tab) { if (tab === 1) settings.openPart(1, "tools"); else settings.openTab(tab) }
        function onProjectSettingsRequested(pid, section) { // (Settings' link to a project's own connected tools)
            if (!backend.projects.some(p => p.id === pid)) return // (gone meanwhile)
            settings.close()
            inbox.close()
            backend.selectProject(pid)
            projectDlg.openFor(true)
            projectDlg.section = section
        }
    }
    ArtifactsBrowser { id: artifactsBrowser; objectName: "artifactsBrowser" }

    // The open artifact, large over the window (ArtifactViewer.qml)
    ArtifactViewer { id: artifactViewer; objectName: "artifactViewer" }
    // A memory file, large over the window (MemoryViewer.qml), opened from the side panel's Memory tab
    MemoryViewer { id: memoryViewer; objectName: "memoryViewerPopup" }
    // The open chat's changes, large over the window (ChangesViewer.qml)
    ChangesViewer { id: changesViewer; objectName: "changesViewer"; source: inspector.changes }
    AutomationsBrowser { id: automations; objectName: "automations" }

    // First launch: choose where the control plane runs; nothing else until that's done.
    Welcome {
        anchors.fill: parent
        visible: !backend.setupDone
        z: 1000
    }
}
