import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1400 // (the coordinator's chat keeps its 760 px column beside the Overview panel)
    height: 860
    minimumWidth: 900
    minimumHeight: 560
    visible: true
    title: backend.project.name ? backend.project.name + " — Switchboard" : "Switchboard"
    color: theme.blur ? "transparent" : Ui.bg // (the desktop shows through the sidebar)

    Material.theme: Material.Dark
    Material.accent: theme.accent
    Material.background: Ui.raised
    Material.foreground: Ui.strong
    Material.roundedScale: Ui.cardCorner

    readonly property bool artifactOpen: backend.artifact.id !== undefined
    // Live screens (an Android device's, a browser's page), each in its own window: one per chat
    // and kind (a chat can have both); Watch again raises it
    property var deviceWindows: ({})
    Component { id: deviceViewerComponent; DeviceViewer {} }
    // (the app's window closing takes them along: a viewer alone would keep the app open with no way back)
    onClosing: { for (const w of Object.values(deviceWindows)) w.close() }
    function watchDevice(tid) { watchScreen(tid, "android") }
    function watchScreen(tid, kind) {
        const key = kind + "/" + tid
        let w = deviceWindows[key]
        if (!w) {
            w = deviceViewerComponent.createObject(null, { threadId: tid, kind: kind })
            if (!w) return
            const all = Object.assign({}, deviceWindows); all[key] = w; deviceWindows = all
            w.closing.connect(() => { const left = Object.assign({}, win.deviceWindows); delete left[key]; win.deviceWindows = left; w.destroy() })
            w.openChat.connect((id) => { backend.selectThread(id); win.raise(); win.requestActivate() })
        }
        w.show()
        if (w.visibility === Window.Minimized) w.showNormal()
        w.raise()
        w.requestActivate()
    }
    // What stands beside the sidebar: "work" or "chat" (the open project's page, its two tabs; an
    // agent's chat is always "chat"), "dashboard" (an overview across projects: its sidebar entry
    // or Ctrl+D) or "operator" (the server's assistant: its entry or Ctrl+O, while the server has
    // it). The app opens on the Dashboard. Picking a chat or switching projects goes back to the
    // project, but the chat the app opens by itself at start doesn't (backend.autoSelecting).
    property string view: "dashboard"
    // A page over the current view ("settings" or "automations"): what shows is over || view,
    // so leaving a page is just clearing over — the view underneath never moved.
    property string over: ""
    readonly property string shown: over || view
    readonly property bool onProject: over === "" && (view === "chat" || view === "work")
    // false: Automations holds a draft or a save; the view may still change underneath,
    // the page stays. close() on the page is its own decision, after its guard.
    function uncover() {
        if (over === "automations" && automations.held) { automations.nudge(); return false }
        if (over === "settings" && settings.held) { settings.nudge(); return false } // (a pairing code is showing)
        over = ""; return true
    }
    // (Settings from outside the page: a held Automations draft keeps its page)
    function settingsFree() {
        if (over === "automations" && automations.held) { automations.nudge(); return false }
        return true
    }
    function openSettings(tab) {
        if (settingsFree()) settings.openTab(tab)
    }
    function cover(p) { if (over !== p && uncover()) over = p }
    property string projectView: "" // the tab under the Dashboard or Operator ("": not shown yet, so the one kept)
    // A project opens on the tab last picked there, and on Chat while it has no work
    property bool tabPicked: false
    readonly property string keptTab: (backend.projectId, view, String(backend.pref("project/" + backend.projectId + "/tab", "")))
    function projectTab() {
        tabPicked = false
        return backend.workSupported && String(backend.pref("project/" + backend.projectId + "/tab", "")) !== "chat" ? "work" : "chat"
    }
    function pickTab(tab) {
        tabPicked = true
        backend.setPref("project/" + backend.projectId + "/tab", tab)
        view = tab
    }
    property string shownProject: "" // the project last shown, to tell a switch from a refresh
    function showProject() { view = projectView || projectTab() }
    function toggleView(page) {
        if (over) { if (uncover()) view = page; return } // (from a page over, its key shows the page, it doesn't toggle it away)
        if (view === page && page === "dashboard" && dashboardPage.pieceShown) dashboardPage.closePiece()
        else if (view === page) showProject()
        else view = page
    }
    function openDashboard() {
        if (over === "automations") { automations.pressEscape(); if (over === "") view = "dashboard"; return }
        if (over === "settings") { if (uncover()) view = "dashboard"; return }
        toggleView("dashboard")
    }
    // Needs you, in full, on the Dashboard (a notification, an item's row): Esc goes back to where
    // the user was. What is open over the window closes, unless it holds an edit.
    property string needsFrom: ""
    function openNeeds(id) {
        if (!uncover()) return
        for (const p of win.popups)
            if (p.visible) p.pressEscape ? p.pressEscape() : p.close()
        if (view !== "dashboard") needsFrom = view
        view = "dashboard"
        dashboardPage.openNeeds(id)
    }
    function leavePage() {
        if (view === "dashboard" && dashboardPage.mode === "needs" && needsFrom === "") {
            dashboardPage.mode = "all"
            return dashboardPage.takeFocus()
        }
        if (view === "dashboard" && dashboardPage.pieceShown) return dashboardPage.closePiece()
        if (view === "dashboard" && needsFrom === "operator") view = "operator"; else showProject()
    }
    function openProject(id) {
        if (id !== backend.projectId) return backend.selectProject(id) // (its page follows: onProjectChanged)
        if (uncover()) {
            showProject()
            backend.openMain()
        }
    }
    function openChat(id) { if (uncover()) { view = "chat"; backend.selectThread(id) } }
    // (a page takes the focus while it shows; hand it back when it closes, or the keyboard
    //  lands on a hidden item and typing goes nowhere until the chat is clicked)
    function focusView() {
        if (over !== "") return
        if (view === "work") Qt.callLater(() => { if (workPage.visible && !win.popupOpen) workPage.forceActiveFocus() })
        if (view === "chat")
            Qt.callLater(() => { if (chat.visible) chat.composer.forceActiveFocus() })
        else if (view === "operator")
            Qt.callLater(() => { if (operatorPage.visible && !win.popupOpen) operatorPage.composer.forceActiveFocus() })
    }
    onOverChanged: if (over === "") focusView() // (the page itself takes the keyboard when it shows)
    // (focus inside a page: its own Esc handler owns the key, the window's stands down)
    property bool focusInPage: false
    onActiveFocusItemChanged: {
        focusInPage = false
        for (let p = win.activeFocusItem; p; p = p.parent)
            if (p === settings || p === automations) { focusInPage = true; break }
    }
    onViewChanged: {
        uncover() // (the view changed underneath: a page over it leaves with it)
        if (view !== "dashboard") needsFrom = ""
        if (view === "chat" || view === "work") projectView = view // (onProject may not have followed yet)
        focusView()
    }
    // The dock's views open large over the window (no side panel): Pull requests,
    // Artifacts (list and the one picked), Memory, Skills. An artifact is open only while the
    // Artifacts view shows it.
    property string shownArtifact: "" // the artifact the view last opened (the reopen guard below)
    // the coordinator (a lean chat): only open pull requests
    readonly property bool lean: backend.thread.kind === "orchestrator" && !backend.thread.parent_id
    // which view shows (its pill is marked)
    readonly property string openView: artifactViewer.visible ? "artifacts"
                                     : pullsDialog.visible ? "pulls" : memoryDialog.visible ? "memory"
                                     : skillsDialog.visible ? "skills" : ""
    // The projects sidebar, hidden or shown (its button) as the user last left it
    property bool sidebarOpen: String(backend.pref("layout/sidebarOpen", true)) !== "false" // (QSettings may hand back text)
    readonly property int sidebarWidth: 264
    function toggleSidebar() {
        if (sidebarYields) { win.sidebarPeek = !win.sidebarPeek; return } // (over the chat; the preference stays)
        sidebarOpen = !sidebarOpen
        backend.setPref("layout/sidebarOpen", sidebarOpen)
    }
    // The coordinator's Overview panel (OverviewPanel.qml): at the right of a project's
    // coordinator chat, under its header, always (nothing hides it); not in an agent's chat, a consult agent's,
    // with no chat or over the Dashboard. Its width keeps the transcript's 760 px column whole
    // while it can (760 + 48 = 808): clamp(264, chat area − 808, 316). The chat is never
    // narrower than it gets without the panel (636: the 900 px minimum with the sidebar), so
    // under 1164 px the sidebar yields: drawn hidden, its preference untouched, back by itself
    // when there is room or a chat without the panel opens; its button then
    // show it over the chat (sidebarPeek). Under 744 px (a tiling window manager ignores
    // minimumWidth) the panel goes.
    readonly property bool panelShown: lean && over === "" && view === "chat" && backend.threadId !== "" && width >= 744
    readonly property int chatFloor: 636
    readonly property bool sidebarYields: panelShown && sidebarOpen && width - sidebarWidth - 264 < chatFloor
    readonly property bool sidebarDrawn: sidebarOpen && !sidebarYields
    readonly property int panelWidth: Math.max(264, Math.min(backend.workSupported ? 316 : 320, width - (sidebarDrawn ? sidebarWidth : 0) - 808))
    property bool sidebarPeek: false
    onSidebarYieldsChanged: if (!sidebarYields) win.sidebarPeek = false
    onPopupShownChanged: if (popupShown) win.sidebarPeek = false
    // (the panel going while it has the keyboard: back to the composer)
    onPanelShownChanged: if (!panelShown && (overview.activeFocus || slimWork.activeFocus)) Qt.callLater(() => { if (chat.visible) chat.composer.forceActiveFocus() })
    // start a message in the open chat (a skill's /name), ready for the user to finish and send
    // Starts a message with text (a skill's "/name "), keeping what the user had written: it
    // follows as the skill's words (a skill already there gives way). toMain: in the project's
    // chat, opened first if another (or none) is open.
    property string pendingCompose: ""
    // a deep link's text, for the chat being opened (onDraftRequested): {thread, text}, null none.
    // It goes into that chat's composer alone: another chat opening first drops it.
    property var pendingDraft: null
    function compose(text, toMain) {
        if (!uncover()) return
        if (toMain && (backend.threadId === "" || (backend.thread.parent_id || "") !== "")) {
            pendingCompose = text
            backend.openMain()
            return
        }
        if (backend.threadId === "" || chat.sendQueued) return
        view = "chat" // (the text goes to the chat's composer: the chat must show)
        const draft = chat.composer.text.replace(/^\s*\/[a-z0-9-]*\s*/, "")
        chat.composer.text = text + draft
        chat.composer.cursorPosition = chat.composer.length
        chat.composer.forceActiveFocus()
    }
    // a dock view (its pill, its shortcut): opened large, or closed when it shows
    function inspect(tab) {
        if (!win.onProject || backend.threadId === "") return // (the views belong to the project that shows)
        const views = { pulls: pullsDialog, artifacts: artifactViewer, memory: memoryDialog, skills: skillsDialog }
        const v = views[tab]
        if (!v) return
        // another dialog (or one over a view) has the window: nothing changes under it
        if (win.dialogs.some(d => d.opened) || skillsEditor.viewingFile || win.pageMenuOpen)
            return
        const cur = views[win.openView]
        if (cur && (artifactViewer.busy && cur === artifactViewer || skillsDialog.holdOpen && skillsDialog.visible)) {
            toast.show(qsTr("Save or cancel the edit first.")) // (an edit in progress keeps its view)
            return
        }
        if (cur === v) cur.close() // (its own key again: closed; another's: that one instead)
        else if (cur) win.closeThen(cur, () => v.open())
        else v.open()
    }
    Connections {
        target: backend
        // A click asked for an artifact: the view opens now, on its list, while it comes (a design
        // canvas is a large answer: nothing showed until all of it was there). Not over an edit
        // that holds another view; a click that fails closes what it opened (ArtifactViewer).
        // deleted (here, by an agent, on another device): its manifests go, so a click on what
        // still names it isn't taken for a video's
        function onArtifactsGone(ids) {
            for (const k of Object.keys(Ui.videoManifests))
                if (ids.some(id => k.startsWith(id + "@")))
                    delete Ui.videoManifests[k]
            if (videoViewer.opened && ids.indexOf(videoViewer.aid) >= 0) {
                const own = videoViewer.deleting === videoViewer.aid // (the user's own delete needs no word)
                videoViewer.close()
                if (!own)
                    backend.toast(qsTr("This video was deleted."))
            }
        }
        function onArtifactOpening(id, kind) {
            // a video opens in its own viewer (VideoViewer.qml) once it's here: the card that was
            // clicked has read its manifest already, so the kind is known even when it isn't listed
            if (kind === "video" || Object.keys(Ui.videoManifests).some(k => k.startsWith(id + "@"))) {
                videoViewer.opening = id
                return
            }
            artifactViewer.opening = id
            if (artifactViewer.visible)
                return
            artifactViewer.openedEarly = true
            win.shownArtifact = id
            win.showArtifacts()
        }
        function onArtifactChanged() {
            // Opened from the chat, the Artifacts view, the browser or a link: always the large view.
            // A click stamps userOpen on the artifact (Backend::openArtifact), so a click made
            // while the view is dismissing still shows; a server-side refresh of the artifact
            // being shown or dismissed does not re-open it (Popup.opened is false for the whole
            // exit transition, so guarding on it would undo a dismissal and swallow its close).
            if (!win.artifactOpen)
                return
            const id = backend.artifact.id
            if (backend.artifact.kind === "video") {
                // the viewer keeps its own copy: the app's open artifact is free again (an
                // Artifacts view opened just for this click goes; one the user had open stays)
                if (backend.artifact.userOpen === true || videoViewer.opening === id) {
                    const copy = Object.assign({}, backend.artifact)
                    if (artifactViewer.openedEarly && artifactViewer.opening === id) {
                        artifactViewer.opening = ""
                        artifactViewer.openedEarly = false
                        artifactViewer.close()
                    } else if (artifactViewer.opening === id) {
                        artifactViewer.opening = ""
                    }
                    videoViewer.show(copy)
                }
                if (win.shownArtifact === id)
                    win.shownArtifact = ""
                backend.closeArtifact()
                return
            }
            if (backend.artifact.userOpen === true) {
                win.shownArtifact = id
                win.showArtifacts()
                return
            }
            if (win.shownArtifact === id && (artifactViewer.opened || artifactViewer.visible))
                return
            win.shownArtifact = id
            win.showArtifacts()
        }
    }
    // a request in the app's preview, as every list opens it; where this app can't read one
    // (an older server, a device that isn't an Owner's) its page in the browser
    function openPull(pr) {
        if (!backend.pullPreviewSupported || !backend.ownerSurface) {
            if (pr.url) backend.openLink(pr.url)
            return
        }
        const show = () => {
            if (!win.onProject) { // (over the Dashboard: the list behind it is the project's, not a hidden chat's)
                const was = pullsPanel.scope
                const once = () => { pullsDialog.closed.disconnect(once); pullsPanel.scope = was }
                pullsPanel.scope = "project"
                pullsDialog.closed.connect(once)
            }
            pullsDialog.open()
            pullsPanel.openDetail(pr.repo, pr.number)
        }
        if (pr.project_id && pr.project_id !== backend.projectId) {
            if (dashboardPage.pieceShown) backend.selectProjectBehind(pr.project_id) // (Back finds the piece)
            else backend.selectProject(pr.project_id)
            Qt.callLater(show) // (after its chat took the keyboard: onViewChanged)
        } else show()
    }
    // what takes a view's place opens once the view is gone: closing, it would take the keyboard from it
    function closeThen(view, then) {
        if (!view.visible) { then(); return }
        const once = () => { view.closed.disconnect(once); then() }
        view.closed.connect(once)
        view.close()
    }
    // The Artifacts view takes the place of the view that shows (a link in Memory, Skills or a
    // review comment, the browser): one view at a time, unless an edit holds Skills open.
    function showArtifacts() {
        // (.visible: a view still animating in counts; Memory and Skills stay under a file of
        //  theirs that shows, which goes back to them)
        for (const v of [pullsDialog, memoryDialog, skillsDialog])
            if (v.visible && !(v === skillsDialog && (skillsDialog.holdOpen || skillsEditor.viewingFile))
                    && !(v === memoryDialog && memoryViewer.visible)) v.close()
        artifactViewer.open()
    }
    Connections { // a file:line chip on a review comment: its repository's request opens there
        target: Review
        function onRevealRequested(repo) { // (the coordinator has none: the reveal is dropped, not left for the next chat)
            if (win.lean) { Review.pendingReveal = null; return }
            if (!pullsDialog.opened) pullsDialog.open()
            pullsPanel.openFor(repo)
        }
    }
    property bool everConnected: false // since then a lost connection is the sidebar's line, not a page over everything
    readonly property bool usable: backend.connected && backend.projects.length > 0
    onUsableChanged: if (usable) everConnected = true
    Component.onCompleted: if (usable) everConnected = true
    readonly property bool needsProvider: backend.connected && backend.providers.length === 0
    readonly property bool needsProject: backend.connected && backend.providers.length > 0 && backend.projects.length === 0

    // What a Ctrl+P row does: the open project's views and the open chat's actions (the ••• menu's)
    function runAction(what) {
        const t = backend.thread
        const views = ["pulls", "artifacts", "memory", "skills"]
        if (views.indexOf(what) >= 0) {
            if (backend.threadId === "") return
            if (!uncover()) return
            if (!win.onProject) win.showProject() // (the views belong to the project that shows)
            Qt.callLater(() => win.inspect(what))
        } else if (what === "tools") backend.openProjectSettings(backend.projectId, "network")
        else if (what === "project") projectDlg.openFor(true)
        else if (what === "coordinator") win.compose("", true)
        else if (what === "archived") backend.openArchived(backend.projectId)
        else if (what === "model") picker.open()
        else if (what === "timers") { if (uncover()) { win.view = "chat"; Qt.callLater(() => chat.openTimers()) } }
        else if (what === "operator") backend.askOperatorAbout(t.id)
        else if (what === "stop") backend.stop(!(t.parent_id || ""))
    }
    // The window's keys (Ui.keys): a page's key does nothing while a dialog or view is over the
    // window; the palettes' keys toggle them, one closing the other.
    readonly property bool keysFree: !win.blocked && !win.popupShown
    function togglePalette(p) {
        const other = p === switcher ? actions : switcher
        if (other.shown) other.close()
        if (p.shown) { p.close(); return }
        if (help.shown) help.toggle()
        p.open()
    }
    Shortcut { sequence: "Ctrl+Q"; context: Qt.ApplicationShortcut; onActivated: Qt.quit() }
    // (from Automations too: it leaves as on Esc, unsaved changes asking first)
    Shortcut { sequence: Ui.keys.dashboard; context: Qt.ApplicationShortcut; enabled: win.keysFree; onActivated: win.openDashboard() }
    Shortcut { sequence: Ui.keys.operator; context: Qt.ApplicationShortcut; enabled: win.keysFree && backend.operatorSupported; onActivated: win.toggleView("operator") }
    Shortcut { sequence: Ui.keys.automations; context: Qt.ApplicationShortcut; enabled: win.keysFree; onActivated: win.over === "automations" ? automations.pressEscape() : automations.open() }
    Shortcut { sequence: Ui.keys.machines; context: Qt.ApplicationShortcut; enabled: win.keysFree && backend.ownerSurface; onActivated: win.openSettings(4) }
    // (Settings stays reachable while the window is blocked: the server's address is there)
    Shortcut { sequence: Ui.keys.settings; context: Qt.ApplicationShortcut; enabled: backend.setupDone && (!win.popupShown || win.blocked); onActivated: win.openSettings(0) }
    Shortcut {
        sequence: Ui.keys.switcher
        context: Qt.ApplicationShortcut
        enabled: !win.blocked && (switcher.visible || actions.visible || !win.popupShown)
        onActivated: win.togglePalette(switcher)
    }
    Shortcut {
        sequence: Ui.keys.actions
        context: Qt.ApplicationShortcut
        enabled: !win.blocked && backend.projectId !== "" && (switcher.visible || actions.visible || !win.popupShown)
        onActivated: win.togglePalette(actions)
    }
    // Ctrl+? is Ctrl+Shift+/ on most layouts: Qt matches it as the shifted key
    Shortcut {
        sequences: [Ui.keys.help, "F1"]
        context: Qt.ApplicationShortcut
        enabled: !win.blocked && (help.visible || !win.popupShown)
        onActivated: help.toggle()
        onActivatedAmbiguously: help.toggle()
    }
    // where the control plane runs isn't chosen yet (Welcome covers the window), the server and
    // this app can't work together (VersionBlock does), or this device isn't paired yet (the
    // gate does): the shortcuts to what's under are off (quitting stays, and Settings after
    // Welcome)
    readonly property bool blocked: !backend.setupDone || versionBlock.active || securityGate.active
    // a dialog with its own Ctrl+S is open: the editors behind it leave the key alone
    readonly property bool saveKeyTaken: (automations.opened && Ui.modals === 0) || projectDlg.opened || memoryViewer.opened
    // The window's popups, in one place: the dialogs over it, and the dock's views (opened
    // large over it, one at a time). A page's own menu (the Dashboard's feed, Operator's
    // pickers) takes Esc for itself but leaves the window usable. Settings and Automations
    // are pages (win.over), not popups.
    readonly property var dialogs: [picker, projectDlg, artifactsBrowser, videoViewer, memoryViewer, help]
    readonly property var popups: dialogs.concat([artifactViewer, workPage.pictures, pullsDialog, memoryDialog, skillsDialog, switcher, actions])
    readonly property bool pageMenuOpen: dashboardPage.menuOpen || operatorPage.menuOpen || workPage.menuOpen
    readonly property bool popupOpen: popups.some(p => p.opened) || pageMenuOpen || confirmDialog.opened || approvalRequest.opened
    // (also while one animates in or out)
    readonly property bool popupShown: popups.some(p => p.visible)
    Shortcut {
        sequence: "Esc"
        context: Qt.ApplicationShortcut
        // (not while the picture's save dialog is up: Esc is that dialog's, the viewer under it stays)
        enabled: backend.setupDone && (!win.blocked || win.over !== "") && !win.focusInPage && !win.popupOpen && !chat.skillListOpen && !imageSaver.visible && (lightbox.visible || docViewer.shown || win.artifactOpen || !win.onProject || win.view === "work" && workPage.canBack || win.sidebarPeek)
        onActivated: win.over === "automations" ? automations.pressEscape() : win.over === "settings" ? settings.pressEscape() : lightbox.visible ? lightbox.hide() : docViewer.shown ? docViewer.back() : win.sidebarPeek ? win.sidebarPeek = false : win.artifactOpen ? backend.closeArtifact() : win.view === "work" ? workPage.back() : win.leavePage()
    }

    Connections {
        target: backend
        function onToast(message) { toast.show(backend.withModelNames(message)) }
        function onMessageFailed(text, error) { toast.show(qsTr("Not sent: %1").arg(backend.withModelNames(error))) }
        function onThreadSelected() {
            // (a draft waits for its own chat alone: any other chat opening drops it)
            const draft = win.pendingDraft && win.pendingDraft.thread === backend.threadId ? win.pendingDraft : null
            win.pendingDraft = null
            if (backend.autoSelecting && win.pendingCompose === "" && !draft)
                return // the app opened it by itself: what shows stays
            if (!uncover()) return
            // (a chat was picked, or a compose opened one: show it; a project opened: its tab)
            win.view = backend.projectOpening && win.pendingCompose === "" ? win.projectTab() : "chat"
            win.sidebarPeek = false // (picked from the sidebar shown over the chat: it goes)
            if (draft) Qt.callLater(() => { if (backend.threadId === draft.thread) chat.putDraft(draft.text) })
            else if (win.pendingCompose !== "") { const t = win.pendingCompose; win.pendingCompose = ""; Qt.callLater(() => win.compose(t)) }
            else if (win.view === "chat") Qt.callLater(() => { if (!win.popupShown && chat.visible) chat.composer.forceActiveFocus() })
        }
        function onProjectChanged() { // a different project: its page (not its data refreshing)
            if (backend.projectId === win.shownProject)
                return
            win.shownProject = backend.projectId
            if (!backend.autoSelecting) {
                if (uncover()) win.view = win.projectTab()
            } else if (!win.onProject)
                win.projectView = ""
        }
        function onThreadRequested(id) { // the open chat asked for again: show it
            if (!backend.autoSelecting && id === backend.threadId) { if (uncover()) win.view = backend.projectOpening ? win.projectTab() : "chat" }
        }
        function onWorkChanged() { // (nothing there yet: the chat is where it starts)
            if (win.view === "work" && !win.tabPicked && (backend.workLoaded ? !(backend.work.cards || []).length : backend.workError !== "" && win.keptTab === ""))
                win.view = "chat"
        }
    }

    // Right-to-left languages mirror the window; the Translator sets the
    // application's layout direction.
    Item {
        id: page
        anchors.fill: parent
        // (a cover's own MouseArea can't keep taps from the handlers under it: see the RowLayout)
        enabled: backend.setupDone && (!win.blocked || win.over === "settings")
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        Rectangle { // what's read stands on a solid ground
            anchors { fill: parent; leftMargin: sidebarSlot.visible ? sidebarSlot.width : 0 }
            color: Ui.bg
        }
        RowLayout {
            anchors.fill: parent
            // A tap in a popup also reaches the tap handlers of whatever lies under it (Qt gives
            // pointer handlers under an accepted press a passive grab, and empty popup areas
            // accept nothing): nothing here acts while a popup shows.
            enabled: !win.popupShown
            spacing: 0
            Item { // the sidebar slides under the chat's edge when hidden, keeping its own width
                id: sidebarSlot
                objectName: "sidebarSlot"
                // (while blocked, the only way on from Settings is Esc, back to the block)
                enabled: !win.blocked
                Layout.preferredWidth: win.sidebarDrawn ? win.sidebarWidth : 0
                Layout.fillHeight: true
                clip: true
                visible: Layout.preferredWidth > 0.5
                Behavior on Layout.preferredWidth { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } }
                Sidebar {
                    objectName: "sidebar"
                    // (shown over the chat while it has yielded to the Overview panel: the same one, moved)
                    parent: win.sidebarPeek ? peekSheet : sidebarSlot
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.right: parent.right // (mirrored: the left, still the chat's side)
                    width: win.sidebarWidth
                    onNewProject: projectDlg.openFor(false)
                    onOpenSettings: win.openSettings(0)
                    onOpenServer: win.openSettings(3)
                    onOpenBackups: win.openSettings(6)
                    onOpenMachines: win.openSettings(4)
                    onOpenAutomations: automations.open()
                    onOpenDashboard: { win.sidebarPeek = false; win.toggleView("dashboard") }
                    onOpenOperator: { win.sidebarPeek = false; win.toggleView("operator") }
                    view: win.shown === "work" ? "chat" : win.shown // (the project whose page shows)
                    onHide: win.toggleSidebar()
                }
            }
            ChatPane {
                id: chat
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: win.shown === "chat" // a page stands in its place while it shows
                sideInset: win.panelShown ? win.panelWidth : 0
                onShowWork: win.pickTab("work")
                onPickModel: picker.open()
                modelPickerOpen: picker.visible
                onOpenImage: (items, index) => lightbox.show(items, index)
                onOpenDocument: (doc) => docViewer.show(doc)
                onSaveImage: (item) => imageSaver.save(item, win.activeFocusItem)
                onEditProject: projectDlg.openFor(true)
                openTab: win.openView
                onInspect: (tab) => win.inspect(tab)
                sidebarOpen: win.sidebarDrawn
                onShowSidebar: win.toggleSidebar()
                WorkList { // the project's work beside its chat
                    id: slimWork
                    objectName: "slimWork"
                    slim: true
                    anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom
                    anchors.topMargin: chat.headerHeight
                    width: win.panelWidth
                    visible: win.panelShown && backend.workSupported
                    onVisibleChanged: if (visible) backend.loadWork()
                    Connections { target: backend; function onThreadSelected() { if (slimWork.visible) backend.loadWork() } }
                    enabled: !chat.menuOpen
                    onOpened: (id) => { workPage.kept = ""; win.pickTab("work"); workPage.openCard(id) }
                    onOpenInboxAt: (id) => win.openNeeds(id)
                    onOpenResources: chat.openResources()
                    onLinkActivated: (link) => backend.openLink(link)
                    onLeave: chat.composer.forceActiveFocus()
                    Rectangle { width: 1; height: parent.height; color: Ui.line }
                }
                OverviewPanel { // (a server without Work cards)
                    id: overview
                    anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom
                    anchors.topMargin: chat.headerHeight
                    width: win.panelWidth
                    visible: win.panelShown && !backend.workSupported
                    enabled: !chat.menuOpen
                    openingArtifact: artifactViewer.opening
                    onOpenNeeds: win.openNeeds("")
                    onOpenInboxAt: (id) => win.openNeeds(id)
                    onOpenPulls: win.inspect("pulls")
                    onOpenPull: (pr) => win.openPull(pr)
                    onOpenArtifacts: win.inspect("artifacts")
                    onOpenMemory: win.inspect("memory")
                    onCloseView: win.inspect(win.openView)
                    openTab: win.openView
                    onOpenResources: (id) => { backend.selectThread(id); chat.openResources() }
                    onLeave: chat.composer.forceActiveFocus()
                }
            }
            WorkPage {
                id: workPage
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: win.shown === "work"
                sidebarOpen: win.sidebarDrawn
                openTab: win.openView
                onShowSidebar: win.toggleSidebar()
                onShowChat: win.pickTab("chat")
                onInspect: (tab) => win.inspect(tab)
                onEditProject: projectDlg.openFor(true)
                onOpenPull: (pr) => win.openPull(pr)
                onOpenInboxAt: (id) => win.openNeeds(id)
                onSaveImage: (item, from) => imageSaver.save(item, from)
                // (agents at work change their cards several times a second: beside the chat they can wait a little)
                Binding { target: backend; property: "workReadAfter"; value: workPage.visible ? 150 : slimWork.visible ? 1500 : -1 }
                Binding { target: Ui; property: "pageTabs"; value: win.over !== "" || workPage.visible || dashboardPage.pieceShown }
            }
            DashboardPage {
                id: dashboardPage
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: win.shown === "dashboard"
                onModeChanged: if (mode === "all") win.needsFrom = ""
                onOpenChat: (threadId) => win.openChat(threadId)
                onOpenProject: (id) => win.openProject(id)
                onOpenMedia: (card, index) => workPage.openMedia(card, index)
                onOpenUsage: win.openSettings(2)
                onOpenPull: (pr) => win.openPull(pr)
            }
            OperatorPage {
                id: operatorPage
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: win.shown === "operator"
                onOpenSettings: win.openSettings(11)
                onOpenThread: (threadId) => win.openChat(threadId)
                onOpenImage: (items, index) => lightbox.show(items, index)
                onOpenDocument: (doc) => docViewer.show(doc)
                onSaveImage: (item) => imageSaver.save(item, win.activeFocusItem)
            }
            // Pages over the current view (win.over), not popups: Esc returns to the view
            // underneath. A draft in Automations holds the page (uncover refuses).
            Settings {
                id: settings
                objectName: "settings"
                blockedHint: win.blocked
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: win.over === "settings"
                onShowRequested: win.cover("settings")
                onLeaveRequested: if (win.over === "settings") win.over = ""
            }
            AutomationsBrowser {
                id: automations
                objectName: "automations"
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: win.over === "automations"
                onShowRequested: win.cover("automations")
                onLeaveRequested: if (win.over === "automations") win.over = ""
            }
        }

        // The sidebar over the chat's edge, while it has yielded to the Overview panel: closed by
        // picking anything in it, Esc, a click outside it or its key again
        MouseArea {
            objectName: "sidebarPeekCatcher"
            anchors.fill: parent
            visible: win.sidebarPeek
            onPressed: (mouse) => { win.sidebarPeek = false; mouse.accepted = true }
        }
        Item {
            id: peekSheet
            objectName: "sidebarPeek"
            anchors.left: parent.left // (mirrored: the right)
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: win.sidebarWidth
            visible: win.sidebarPeek
            Rectangle { anchors.fill: parent; color: Ui.sidebar }
            SoftShadow { z: -1; anchors.fill: parent; radius: 0; offsetY: 0; blur: 24 }
        }

        // ---- first run ----
        Rectangle {
            objectName: "firstRun"
            anchors.fill: parent
            color: Ui.bg
            visible: opacity > 0
            opacity: win.over !== "settings" && ((!backend.connected && !win.everConnected) || win.needsProvider || win.needsProject) ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Ui.slow } }
            Column {
                anchors.centerIn: parent
                width: 460
                spacing: 16
                AppIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 56 }
                Text {
                    textFormat: Text.PlainText
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: !backend.connected ? qsTr("Connecting to Switchboard…") : win.needsProvider ? qsTr("Add your first model") : qsTr("Create your first project")
                    color: Ui.strong; font.pixelSize: Ui.fontHead; font.weight: Font.DemiBold
                }
                Text {
                    textFormat: Text.PlainText
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    color: Ui.muted; font.pixelSize: Ui.fontBody
                    text: !backend.connected ? (backend.error || qsTr("Waiting for the server on this computer."))
                        : win.needsProvider ? qsTr("Connect a model: your own OpenAI-compatible server, or a vendor's API.")
                        : qsTr("A project holds your repositories, the bootstrap script for its containers, memory and chats.")
                }
                Spinner { anchors.horizontalCenter: parent.horizontalCenter; running: !backend.connected; size: 18 }
                PrimaryButton {
                    objectName: "firstRunButton"
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: !backend.connected
                    quiet: true
                    text: qsTr("Connect to a server…")
                    onClicked: win.openSettings(3)
                }
                PrimaryButton {
                    objectName: "firstRunButton"
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: backend.connected
                    text: win.needsProvider ? qsTr("Add a model provider") : qsTr("Create a project")
                    onClicked: win.needsProvider ? win.openSettings(0) : projectDlg.openFor(false)
                }
            }
        }

        Toast { // over the viewer (a download from it says so) and over an open dialog
            id: toast
            objectName: "toast"
            parent: win.popupShown || confirmDialog.visible ? Overlay.overlay : page
            z: 250
        }

        DocumentViewer { id: docViewer }
        Lightbox { id: lightbox; objectName: "lightbox"; onSaveImage: (item) => imageSaver.save(item, lightbox) }
        ImageSaver {
            id: imageSaver
            objectName: "imageSaver"
        }
    }
    Connections { // a download ended where its own row doesn't show it
        target: backend.downloads
        function onTold(message, action, key) { (videoViewer.opened ? videoViewer.toast : toast).show(message, action, action ? () => backend.downloads.act(key) : null) }
    }
    HelpOverlay { id: help; objectName: "help" }

    ModelPicker { id: picker; objectName: "picker"; chip: chat.modelChipItem }
    ChatSwitcher { id: switcher }
    ProjectActions { id: actions; onAct: (what) => win.runAction(what) }
    ProjectDialog { id: projectDlg; objectName: "projectDlg"; onCompose: (text) => win.compose(text, true) }
    Connections { // an inbox item's "Sign in", a project's Open Settings: Settings → Connections → Connected tools
        target: backend
        function onSettingsRequested(tab) { if (!settingsFree()) return; if (tab === 1) settings.openPart(1, "tools"); else win.openSettings(tab) }
        function onArchivedRequested(projectId) { if (settingsFree()) settings.openArchived(projectId) }
        // (Operator gone from the server, /whoami says: its page goes with it)
        function onServerChanged() { if (win.view === "operator" && !backend.operatorSupported) win.showProject() }
        function onOperatorRequested() { if (uncover()) win.view = "operator" }
        // a deep link's draft: that chat, the text in its composer (never sent from here)
        function onDraftRequested(threadId, text) {
            if (!uncover()) return
            if (backend.threadId === threadId) {
                win.view = "chat"
                chat.putDraft(text)
                return
            }
            win.pendingDraft = { thread: threadId, text: text }
            backend.selectThread(threadId)
            if (backend.threadId !== threadId) // (it didn't open: the text goes nowhere else)
                win.pendingDraft = null
        }
        function onDeviceWatchRequested(tid) { win.watchDevice(tid) }
        function onBrowserWatchRequested(tid) { win.watchScreen(tid, "browser") }
        function onMachineRequested(id, tab) { // a resource notice's Open: that machine's sheet, over Settings → Machines
            if (settingsFree()) settings.openMachine(id, tab)
        }
        function onProjectSettingsRequested(pid, section) { // (Settings' link to a project's own connected tools)
            if (!backend.projects.some(p => p.id === pid)) return // (gone meanwhile)
            if (!uncover()) return
            backend.selectProject(pid)
            projectDlg.openFor(true)
            projectDlg.section = section
        }
    }
    Connections { // a click on a desktop notification (notifier.cpp, which brought the window forward)
        target: notifier
        function onOpenItem(item) { Ui.machineNotice(item) ? Ui.openServerItem(item) : win.openNeeds(item.id) } // (where it's settled)
        function onOpenInbox() { win.openNeeds("") } // (several at once)
        function onOpenApproval(id) { backend.reviewApproval(id) }
        function onOpenChat(projectId, threadId) { // a chat that finished its turn
            win.openChat(threadId)
        }
    }
    ArtifactsBrowser { id: artifactsBrowser; objectName: "artifactsBrowser"; holdArtifact: artifactViewer.busy }

    // ---- the dock's views, large over the window ----
    // The project's artifacts: the list and the one picked (ArtifactViewer.qml)
    ArtifactViewer { id: artifactViewer; objectName: "artifactViewer"; onBrowseRequested: artifactsBrowser.open() }
    // a video the agent made: watch it and send notes on it (VideoViewer.qml)
    VideoViewer { id: videoViewer }
    // Pull requests: the coordinator's lists only the open ones
    ModalFrame {
        id: pullsDialog
        objectName: "pullsDialog"
        size: pullsPanel.detailed ? "viewer" : "medium" // (a diff wants the room)
        bare: pullsPanel.detailed
        title: win.lean ? qsTr("Open pull requests") : qsTr("Pull requests")
        note: pullsPanel.summary
        holdHeight: !pullsPanel.detailed
        headerActions: [
            Segmented {
                objectName: "pullsScope"
                visible: pullsPanel.root !== "" && pullsPanel.any
                options: [{ key: "chat", label: qsTr("This chat") }, { key: "project", label: qsTr("Project") }]
                cellMin: 78
                current: pullsPanel.scope
                onPicked: (k) => pullsPanel.scope = k
            },
            IconButton {
                objectName: "pullsReload"
                visible: pullsPanel.any
                implicitWidth: 32; implicitHeight: 32
                icon: "refresh-cw"; tip: qsTr("Check again on GitHub/GitLab")
                enabled: !backend.pullsLoading
                onClicked: pullsPanel.recheck()
                RotationAnimator on rotation { running: backend.pullsLoading; from: 0; to: 360; duration: 900; loops: Animation.Infinite; onStopped: if (target) target.rotation = 0 }
            }
        ]
        fillHeight: pullsPanel.implicitHeight
        fill: PullsPanel { id: pullsPanel; anchors.fill: parent; visible: pullsDialog.visible; openOnly: win.lean; onChatOpened: pullsDialog.close(); onClosed: pullsDialog.close() }
    }
    // Memory: the files (one opens over it, in the MemoryViewer)
    ModalFrame {
        id: memoryDialog
        objectName: "memoryDialog"
        title: qsTr("Memory")
        note: memoryView.files.length === 0 ? "" : memoryView.files.length === 1 ? qsTr("1 file") : qsTr("%1 files").arg(memoryView.files.length)
        help: qsTr("Rules, facts and notes every agent of the project reads. Every agent follows RULES.md. Facts, notes and past work come up when a message is about them. Ask an agent to “remember …” or edit here.")
        helpDoc: "concepts/memory.md"
        holdHeight: true
        initialFocus: memoryView.searchField
        onAboutToShow: memoryView.searchField.selectAll() // (typing starts a new search)
        fillHeight: memoryView.implicitHeight
        fill: MemoryView { id: memoryView; anchors.fill: parent; visible: memoryDialog.visible; onOpenFile: (path) => memoryViewer.openFile(path) }
        footer: PrimaryButton { text: qsTr("New note"); icon: "plus"; onClicked: memoryViewer.newNote() }
    }
    // A memory file (MemoryViewer.qml), over the Memory view
    MemoryViewer { id: memoryViewer; objectName: "memoryViewerPopup" }
    // Skills (an edit in progress keeps it open)
    ModalFrame {
        id: skillsDialog
        objectName: "skillsDialog"
        title: qsTr("Skills")
        help: qsTr("Agents load a skill when a task matches it. To run one yourself, start a message with /name.")
        helpDoc: "concepts/skills.md"
        bare: skillsEditor.mode !== "list"
        holdOpen: skillsEditor.mode === "edit" || skillsEditor.saving
        function pressEscape() { if (!holdOpen) close() }
        initialFocus: skillsEditor.mode === "list" && skillsEditor.ownCount > 8 ? skillsSearch : null
        onAboutToShow: skillsSearch.selectAll() // (typing starts a new search)
        headerActions: Field {
            id: skillsSearch
            objectName: "skillsSearch"
            visible: skillsEditor.ownCount > 8
            Layout.preferredWidth: 220
            leftPadding: 30
            placeholderText: qsTr("Search skills")
            onTextChanged: skillsEditor.query = text
            Icon { x: 10; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 14; color: Ui.muted }
        }
        fillHeight: skillsEditor.implicitHeight
        fill: SkillsEditor {
            id: skillsEditor
            anchors.fill: parent
            visible: skillsDialog.visible
            onUseSkill: (name) => { skillsDialog.close(); win.compose("/" + name + " ") }
            onClosed: skillsDialog.close()
        }
    }

    // The three first screens stand over each other too (VersionBlock, SecurityGate, Welcome):
    // only the top one is enabled, as with the page under them.

    // The server and this app can't work together (versions.md): which to update
    VersionBlock { id: versionBlock; objectName: "versionBlock"; anchors.fill: parent; z: 900; enabled: backend.setupDone && !securityGate.active; yielded: win.over === "settings"; onOpenServerSettings: win.openSettings(3) }

    // Device auth: the pairing gate stands in for the app until this device is paired with the
    // server (claim with the bootstrap secret, or a code from an Owner device)
    SecurityGate { id: securityGate; objectName: "securityGate"; anchors.fill: parent; z: 950; enabled: backend.setupDone; yielded: win.over === "settings" }

    // A high-risk change waiting for its confirmation (the bootstrap secret, or a card another
    // Owner device answers): the request behind it waits in the Backend
    ConfirmDialog { id: confirmDialog; objectName: "confirmDialog"; z: 1100 }
    // Another Owner device's confirmation card, popped up here to approve or deny
    ApprovalRequest { id: approvalRequest; objectName: "approvalRequest"; z: 1090 }

    // First launch: choose where the control plane runs; nothing else until that's done.
    Welcome {
        objectName: "welcome"
        anchors.fill: parent
        visible: !backend.setupDone
        z: 1000
    }
}
