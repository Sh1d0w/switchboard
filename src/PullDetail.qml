import QtQuick
import Switchboard
import QtQuick.Controls
import QtQuick.Layouts

// One request in full (the server's /pulls/{repo}/{n}/preview and /diff), in three tabs:
// Overview (gates, description, checks, reviews, commits, the agent, related requests),
// Changes (each file's diff, with line comments for the agent) and Comments (the
// conversation, and a box to post on the host or to the agent), over the merge bar. Each tab
// stays as it was left while another shows. A merge is only ever this
// click, at the head the user has seen, and only with every gate green: a push while the
// user reads asks them to look at the new commit first.
Item {
    id: pd
    objectName: "pullDetail"
    property string repo: ""
    property int number: 0
    property var row: null // the list's row, shown while the preview loads
    signal back()
    signal closed()
    signal chatOpened()
    signal openOther(string repo, int number)

    property var pv: null
    property string error: ""
    property bool loading: false
    property bool again: false // (a fresh read was asked for during another)
    property string seen: "" // the head the user has looked at
    property string method: "squash"
    property bool merging: false
    property bool confirming: false // the merge's confirm step, where the method is picked
    property bool confirmArmed: false // (the confirm sits where the click that opened it was: a double-click mustn't merge)
    onConfirmingChanged: { confirmArmed = false; if (confirming) { armConfirm.restart(); forceActiveFocus() } } // (focus: Esc must reach the confirm step, not the page)
    property string mergeError: ""
    property string pendingLink: ""
    property double now: Date.now()

    property string tab: "overview" // overview | changes | comments
    readonly property bool hostReviews: backend.pullReviewSupported // (the server has /diff and /comments)
    readonly property string agentThread: pv && pv.agent && (backend.threads, backend.chatTitle(pv.agent.thread_id) !== "") ? pv.agent.thread_id : ""

    // ---- the diff: the host's, else (an older server) the agent's branch as it is now
    property var diff: null
    property string diffError: ""
    property bool diffLoading: false
    BranchChanges { id: branch; thread: pd.agentThread; onLoadingChanged: if (!loading) Qt.callLater(pd.go) } // (a jump may wait for it)
    // (a turn's end publishes the branch)
    readonly property bool agentWorking: (backend.threads, ["running", "starting"].includes(backend.chatStatus(agentThread)))
    onAgentWorkingChanged: if (!agentWorking && tab === "changes") loadDiff(false)
    readonly property var branchRepo: (branch.repos, branch.repo(pd.repo))
    readonly property string diffHead: hostReviews ? (diff ? diff.head_sha : "") : branchRepo ? branchRepo.head || "" : ""
    readonly property var diffFiles: {
        if (!hostReviews) return branchRepo ? branchRepo.files || [] : []
        return !diff ? [] : diff.files.map(f => ({ path: f.path, old_path: f.old_path || "", patch: f.patch, omitted: f.omitted || "",
                                                   added: f.omitted === "binary" ? -1 : f.additions, removed: f.omitted === "binary" ? -1 : f.deletions }))
    }
    // line comments live on the agent's branch: only while it is what the diff shows
    readonly property bool reviewable: open && agentThread !== "" && diffHead !== "" && !!branchRepo && branchRepo.head === diffHead
    readonly property string diffNote: {
        if (!pv || !diffFiles.length) return ""
        if (diffHead !== pv.head_sha) return hostReviews ? (diffError !== "" ? qsTr("The new commit's changes couldn't be read: %1").arg(diffError) : qsTr("A new commit came in: reading it…")) : qsTr("The agent's branch as it is now; the request is at %1.").arg(short(pv.head_sha))
        if (open && agentThread !== "" && branchRepo && branchRepo.head && branchRepo.head !== diffHead)
            return qsTr("The agent's branch and this request are at different commits: lines take comments again once it is pushed.")
        return ""
    }
    function loadDiff(refresh) {
        if (!pv) return
        if (tab === "changes" && agentThread !== "" && (open || !hostReviews)) branch.load()
        if (!hostReviews || diffLoading || (!refresh && diff && diff.head_sha === pv.head_sha)) return
        diffLoading = true
        const want = pd.repo + "#" + pd.number, head = pv.head_sha
        backend.request("GET", path() + "/diff" + (refresh ? "?refresh=1" : ""), null, (err, data) => {
            if (want !== pd.repo + "#" + pd.number) return
            pd.diffLoading = false
            pd.diffError = err || data.files_note || ""
            if (!pd.diffError) pd.diff = data
            if (pd.headSha !== head) pd.loadDiff(false) // (a push while it was read)
        })
    }
    onTabChanged: if (tab === "changes") loadDiff(false)
    readonly property string headSha: pv ? pv.head_sha : ""
    onHeadShaChanged: if (headSha !== "") loadDiff(false)
    onAgentThreadChanged: { Review.shownFor = agentThread; if (tab === "changes") loadDiff(false) }
    Component.onDestruction: Review.shownFor = ""

    // a file:line chip in the chat, or a thread's line in Comments
    property var goTo: null
    function openLine(path, side, line, comment) {
        goTo = { path: path, side: side, line: line, comment: comment || "" }
        tab = "changes"
        Qt.callLater(go)
    }
    function go() {
        if (!goTo || !diffFiles.length || (goTo.comment && !reviewable && branch.loading)) return
        const g = goTo
        goTo = null
        if (!changes.reveal(g.path, g.side, g.line, g.comment)) backend.toast(qsTr("%1 is no longer changed in this request").arg(g.path))
    }
    function takeReveal() {
        const r = Review.pendingReveal
        if (!r || !pv || r.repo !== repo) return
        Review.pendingReveal = null
        if (r.tid === backend.threadId) openLine(r.path, r.side, r.line, r.comment)
    }
    onDiffFilesChanged: Qt.callLater(go)
    onReviewableChanged: Qt.callLater(go)
    Connections { target: Review; function onRevealRequested() { Qt.callLater(pd.takeReveal) } }

    // ---- comments
    property bool posting: false
    property string postError: ""
    readonly property string draftKey: projectId === "" ? "" : projectId + "/" + repo + "#" + number
    function post(method, where, body, done) {
        if (posting) return
        posting = true
        postError = ""
        const key = draftKey
        backend.request(method, where, body, (err, data) => {
            if (!err) delete Review.pullDrafts[key]
            if (key !== pd.draftKey) return
            pd.posting = false
            pd.postError = err || ""
            if (err) return
            comments.clearDraft()
            done(data)
        })
    }
    function comment(text) {
        post("POST", path() + "/comments", { body: text }, (c) => {
            pd.pv = Object.assign({}, pd.pv, { comments: (pd.pv.comments || []).concat([c]) })
            comments.toEnd()
            pd.load(true)
        })
    }
    function ask(text) {
        const about = qsTr("About %1 #%2 “%3” (%4):").arg(repo).arg(number).arg(title).arg(pv.url)
        post("POST", "/threads/" + agentThread + "/messages", { text: about + "\n\n" + text }, () => backend.toast(qsTr("Sent to the agent")))
    }

    readonly property bool open: !!pv && pv.state === "open"
    readonly property bool moved: open && seen !== "" && pv.head_sha !== seen
    readonly property bool canMerge: open && pv.mergeable && !moved && !merging
    readonly property var methods: pv && pv.kind === "merge_request"
        ? [{ key: "merge", label: qsTr("Merge commit") }, { key: "squash", label: qsTr("Squash and merge") }]
        : [{ key: "merge", label: qsTr("Merge commit") }, { key: "squash", label: qsTr("Squash and merge") }, { key: "rebase", label: qsTr("Rebase and merge") }]
    function methodAt(sha) {
        return ({ merge: qsTr("Merge at %1"), squash: qsTr("Squash and merge at %1"), rebase: qsTr("Rebase and merge at %1") }[method] || qsTr("Merge at %1")).arg(sha)
    }
    readonly property var commits: pv ? (pv.commits || []).slice().reverse() : [] // newest first
    readonly property var runs: pv && pv.checks ? (pv.checks.runs || []) : []
    readonly property var failing: runs.filter(r => r.status === "failing")
    readonly property var pending: runs.filter(r => r.status === "pending")
    readonly property var passed: runs.filter(r => r.status === "passing")
    readonly property string title: pv ? pv.title : row ? (row.title || "") : ""

    component SectionLabel: Text {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        elide: Text.ElideRight
        color: Ui.strong
        font.pixelSize: Ui.fontBody
        font.weight: Font.DemiBold
    }

    function short(sha) { return (sha || "").slice(0, 7) }
    function ago(iso) {
        const t = Date.parse(iso || "")
        if (isNaN(t)) return ""
        const s = Math.max(0, (pd.now - t) / 1000)
        if (s < 60) return qsTr("just now")
        if (s < 3600) return qsTr("%1 min ago").arg(Math.round(s / 60))
        if (s < 86400) return qsTr("%1 h ago").arg(Math.round(s / 3600))
        return new Date(t).toLocaleDateString(Qt.locale(), Locale.ShortFormat)
    }
    function duration(sec) {
        if (!sec) return ""
        return sec < 60 ? qsTr("%1s").arg(sec) : qsTr("%1m %2s").arg(Math.floor(sec / 60)).arg(String(sec % 60).padStart(2, "0"))
    }
    property string projectId
    Component.onCompleted: { projectId = backend.projectId; load(false) } // (taken once: the open project may change under the detail)
    onCanMergeChanged: if (!canMerge) confirming = false
    function path() { return "/projects/" + pd.projectId + "/pulls/" + encodeURIComponent(pd.repo) + "/" + pd.number }
    function load(refresh) {
        if (pd.loading && refresh) pd.again = true
        if (pd.repo === "" || pd.projectId === "" || pd.loading) return // (the change handlers run before onCompleted takes the project)
        pd.loading = true
        const want = pd.repo + "#" + pd.number
        backend.request("GET", path() + "/preview" + (refresh ? "?refresh=1" : ""), null, (err, data) => {
            if (want !== pd.repo + "#" + pd.number) return
            pd.loading = false
            pd.now = Date.now()
            if (pd.again) { pd.again = false; return pd.load(true) }
            if (err) {
                pd.error = err
                return
            }
            pd.error = ""
            // (the same answer rebuilds nothing: rows, a text selection and the tooltip stay)
            const now = Object.assign({}, data, { fetched: 0 })
            if (JSON.stringify(now) !== JSON.stringify(pd.pv)) pd.pv = now
            if (pd.seen === "") pd.seen = data.head_sha
            Qt.callLater(pd.takeReveal)
        })
    }
    function merge() {
        if (!pd.canMerge) return
        pd.confirming = false
        pd.merging = true
        pd.mergeError = ""
        const want = pd.repo + "#" + pd.number
        backend.request("POST", path() + "/merge", { sha: pd.pv.head_sha, method: pd.method }, (err, data) => {
            if (want !== pd.repo + "#" + pd.number) return
            pd.merging = false
            if (err) {
                pd.mergeError = err
                return pd.load(true)
            }
            pd.pv = Object.assign({}, data, { fetched: 0 })
            backend.loadPulls()
        })
    }
    function reviewNew() {
        pd.seen = pd.pv.head_sha
        pd.confirming = false
        pd.tab = "changes"
    }
    function stepBack() { // Esc steps back out of the confirm step before it closes the request
        if (!confirming) return false
        confirming = false
        return true
    }
    // (the advisor holds nothing any more: its gate shows only on a server where it does, or when it reviews)
    function shownGates(p) {
        return p ? p.gates.filter(g => g.key !== "open" && !(g.key === "advisor" && g.ok && p.agent.advisor === "none")) : []
    }
    function noChecks(p, g) { return g.key === "checks" && g.ok && p.checks.state === "none" }
    function checksPending(p, g) { return g.key === "checks" && !g.ok && p.checks.state === "pending" && !failing.length }
    function gateText(g) {
        if (pv && noChecks(pv, g)) return g.label
        if (g.key === "checks" && pv) {
            const n = runs.length
            const why = failing.length === 1 ? " · " + failing[0].name : failing.length > 1 ? " · " + qsTr("%n failing", "", failing.length) : ""
            return n > 0 ? qsTr("Checks %1/%2").arg(passed.length).arg(n) + why : qsTr("Checks")
        }
        if (g.key === "threads" && pv)
            return g.ok ? qsTr("Threads resolved") : pv.unresolved === 1 ? qsTr("1 open thread") : qsTr("%1 open threads").arg(pv.unresolved || 0)
        return g.label
    }

    function checksBlocker() {
        if (failing.length) return qsTr("%1 failing").arg(failing.map(r => r.name).join(", "))
        switch (pv.checks.state) {
        case "failing": return qsTr("checks failing")
        case "pending": return pv.checks.note || qsTr("checks still running")
        case "none": return qsTr("no checks ran") // (a server that holds the merge for it)
        default: return pv.checks.note || qsTr("checks unknown")
        }
    }
    // the Checks section without runs or a note
    function checksEmpty() {
        return ({ passing: qsTr("Checks passing"), failing: qsTr("Checks failing"), pending: qsTr("Checks still running"),
                  unknown: qsTr("Checks unknown") })[pv ? pv.checks.state : ""] || qsTr("No checks ran on this commit")
    }
    // what keeps it from merging, as the merge bar says it ("ui-tests failing, 1 open thread")
    function blockers() {
        if (!pv) return ""
        const out = []
        for (const g of pv.gates || []) {
            if (g.ok || g.key === "open") continue
            switch (g.key) {
            case "checks": out.push(checksBlocker()); break
            case "conflict": out.push(qsTr("conflicts with %1").arg(pv.base)); break
            case "draft": out.push(qsTr("still a draft")); break
            case "advisor": out.push(pv.agent.advisor === "running" ? qsTr("the advisor is still reviewing")
                                     : pv.agent.advisor === "stale" ? qsTr("the advisor reviewed an older commit") : qsTr("no advisor review yet")); break
            case "tester": case "reviewer": out.push(g.label.charAt(0).toLowerCase() + g.label.slice(1)); break
            case "changes": out.push(pv.reviews_note ? pv.reviews_note : qsTr("changes requested")); break
            case "threads": out.push(pv.threads_note ? pv.threads_note : pv.unresolved === 1 ? qsTr("1 open thread") : qsTr("%1 open threads").arg(pv.unresolved)); break
            default: out.push(g.detail || g.label)
            }
        }
        return out.join(", ")
    }

    onRepoChanged: reset()
    onNumberChanged: reset()
    function reset() { pv = null; error = ""; seen = ""; mergeError = ""; pendingLink = ""; merging = false; confirming = false; method = "squash"; loading = false; again = false; flick.contentY = 0
        tab = "overview"; diff = null; diffError = ""; diffLoading = false; goTo = null; posting = false; postError = ""; changes.path = ""; load(false) }
    // a push, a check or a review while the user reads: seen on the next look (the server
    // reads the host again only when the request changed there)
    Timer { interval: 30000; repeat: true; running: pd.visible && pd.open && !pd.merging; onTriggered: pd.load(false) }
    onVisibleChanged: if (visible && pv && open && !merging) load(false) // (back from another view: read it now, not in 30 s)
    Timer { interval: 30000; repeat: true; running: pd.visible; onTriggered: pd.now = Date.now() }
    Timer { id: armConfirm; interval: Qt.styleHints.mouseDoubleClickInterval + 100; onTriggered: pd.confirmArmed = true }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout { // the request
            Layout.fillWidth: true
            Layout.leftMargin: 8
            Layout.rightMargin: 12
            Layout.topMargin: 10
            spacing: 6
            IconButton { objectName: "pullBack"; icon: "arrow-left"; tip: qsTr("All pull requests"); onClicked: pd.back() }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                RowLayout {
                    spacing: 8
                    Layout.fillWidth: true
                    Text {
                        objectName: "pullTitle"
                        Layout.fillWidth: implicitWidth > parent.width - 140
                        textFormat: Text.PlainText
                        text: pd.title
                        elide: Text.ElideRight
                        color: Ui.strong
                        font.pixelSize: Ui.fontLarge
                        font.weight: Font.DemiBold
                    }
                    Chip { // (an open request's state is in its gates; the chip says only draft, merged or closed)
                        visible: !!pd.pv && (pd.pv.state !== "open" || !!pd.pv.draft)
                        readonly property var look: pd.pv ? Ui.prLook(pd.pv.state, !!pd.pv.draft) : ({ text: "", tint: Ui.muted })
                        text: look.text
                        tint: look.tint
                        plain: true
                    }
                    Item { Layout.fillWidth: true }
                }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: Ui.muted
                    font.pixelSize: Ui.fontBody
                    text: {
                        const p = pd.pv
                        const out = [qsTr("%1 #%2").arg(pd.repo).arg(pd.number)]
                        if (p) {
                            out.push(p.base + " ← " + p.branch)
                            out.push(qsTr("head %1").arg(pd.short(p.head_sha)))
                            out.push((p.commits || []).length === 1 ? qsTr("1 commit") : qsTr("%1 commits").arg((p.commits || []).length))
                            out.push((p.changed_files === 1 ? qsTr("1 file") : qsTr("%1 files").arg(p.changed_files)) + "  +" + p.additions + " −" + p.deletions)
                        }
                        return out.join("  ·  ")
                    }
                }
            }
            PrimaryButton {
                objectName: "pullOpenChatButton"
                visible: !!pd.pv && pd.pv.agent && (backend.threads, backend.chatTitle(pd.pv.agent.thread_id) !== "")
                quiet: true
                icon: "message-square"
                text: qsTr("Open chat")
                onClicked: { backend.selectThread(pd.pv.agent.thread_id); pd.chatOpened() }
            }
            IconButton {
                objectName: "pullInBrowser"
                visible: !!pd.pv && !!pd.pv.url
                icon: "external-link"
                tip: qsTr("Open on GitHub/GitLab")
                onClicked: backend.openLink(pd.pv.url)
            }
            IconButton {
                objectName: "pullDetailReload"
                icon: "refresh-cw"; iconSize: 14; tip: qsTr("Check again on GitHub/GitLab")
                enabled: !pd.loading
                onClicked: { pd.load(true); pd.loadDiff(true) }
                RotationAnimator on rotation { running: pd.loading; from: 0; to: 360; duration: 900; loops: Animation.Infinite; onStopped: if (target) target.rotation = 0 }
            }
            CloseButton { objectName: "pullClose"; onClicked: pd.closed() }
        }

        ErrorBanner { // a failed re-read while the last answer stays on screen
            objectName: "pullPollError"
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            Layout.topMargin: 8
            text: pd.pv ? pd.error : ""
            onDismissed: pd.error = ""
        }

        Row {
            id: tabs
            objectName: "pullTabs"
            Layout.fillWidth: true
            Layout.leftMargin: 10
            Layout.topMargin: 8
            visible: !!pd.pv
            spacing: 2
            Repeater {
                model: [
                    { key: "overview", label: qsTr("Overview") },
                    { key: "changes", label: qsTr("Changes") },
                    { key: "comments", label: qsTr("Comments") }
                ]
                delegate: Rectangle {
                    id: tabItem
                    required property var modelData
                    readonly property bool current: pd.tab === modelData.key
                    readonly property int n: !pd.pv ? 0 : modelData.key === "changes" ? pd.pv.changed_files : modelData.key === "comments" ? comments.items.length : 0
                    objectName: "pullTab-" + modelData.key
                    width: boldWidth.implicitWidth + 20 // (the current one is bold: the others stay put)
                    height: 34
                    radius: Ui.rowCorner
                    color: jh.hovered ? Ui.lit : "transparent"
                    activeFocusOnTab: true
                    Accessible.role: Accessible.PageTab
                    Accessible.name: modelData.label
                    Accessible.selected: current
                    Accessible.onPressAction: pd.tab = modelData.key
                    Keys.onPressed: (e) => { if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter || e.key === Qt.Key_Space) { pd.tab = modelData.key; e.accepted = true } }
                    Rectangle { anchors.fill: parent; radius: parent.radius; color: "transparent"; border.width: 2; border.color: Ui.accent; visible: parent.activeFocus && Ui.showsFocus }
                    Text { id: boldWidth; visible: false; textFormat: Text.PlainText; text: jl.text; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                    Text {
                        id: jl
                        anchors.centerIn: parent
                        textFormat: Text.PlainText
                        text: tabItem.modelData.label + (tabItem.n > 0 ? "  " + tabItem.n : "")
                        color: tabItem.current ? Ui.strong : Ui.muted
                        font.pixelSize: Ui.fontBody
                        font.weight: tabItem.current ? Font.DemiBold : Font.Normal
                    }
                    Rectangle { visible: tabItem.current; anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter; width: jl.implicitWidth; height: 2; radius: height / 2; color: Ui.accent }
                    HoverHandler { id: jh; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: pd.tab = tabItem.modelData.key }
                }
            }
        }
        Rectangle { Layout.fillWidth: true; height: 1; color: Ui.line; visible: tabs.visible }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            Text { // loading, or why not
                anchors.centerIn: parent
                width: Math.min(parent.width - 48, 420)
                visible: !pd.pv
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: pd.error !== "" ? pd.error : qsTr("Reading the request from GitHub/GitLab…")
                color: pd.error !== "" ? Ui.bad : Ui.muted
                font.pixelSize: Ui.fontBody
            }

            Flickable {
                id: flick
                anchors.fill: parent
                visible: !!pd.pv && pd.tab === "overview"
                objectName: "pullOverview"
                clip: true
                contentWidth: width
                contentHeight: body.implicitHeight + 24
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { active: wheeling.running || hovered || pressed || flick.moving }
                Timer { id: wheeling; interval: 400 } // (the wheel isn't "moving", which shows the bar)
                // The wheel anywhere on the page. Never Flickable's own: it drags a swipe it didn't
                // see begin (one the description or a log had) from where its last one was.
                WheelHandler {
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                    onWheel: (e) => flick.wheelBy(e, flick)
                }
                // (a swipe by its pixels; a notch by its angle: on Wayland it has a few pixels too)
                function travel(e) {
                    if (e.phase !== Qt.NoScrollPhase && e.pixelDelta.y !== 0)
                        return e.pixelDelta.y
                    return e.angleDelta.y / 120 * Application.styleHints.wheelScrollLines * 24
                }
                // Written at once, as in the chat (TranscriptWheel): a flick lags and adds up.
                function wheelBy(e, view) {
                    const dy = travel(e)
                    if (dy === 0) // (a swipe's end, a sideways step)
                        return
                    view.cancelFlick()
                    if (view === flick)
                        wheeling.restart()
                    view.contentY = Math.max(0, Math.min(view.contentY - dy, view.contentHeight - view.height))
                }

                ColumnLayout {
                    id: body
                    x: 16
                    y: 12
                    width: flick.width - 32
                    spacing: 20

                    Flow { // the gates
                        id: gates
                        objectName: "pullGates"
                        Layout.fillWidth: true
                        spacing: 18
                        Repeater {
                            model: pd.shownGates(pd.pv)
                            delegate: Chip {
                                required property var modelData
                                objectName: "pullGate"
                                plain: true
                                readonly property var stage: modelData.state ? Ui.stageLook(modelData.state)
                                                             : pd.pv && pd.noChecks(pd.pv, modelData) ? { icon: "circle-dashed", tint: Ui.muted }
                                                             : pd.pv && pd.checksPending(pd.pv, modelData) ? Ui.stageLook("running") : null
                                icon: stage ? stage.icon : modelData.ok ? "circle-check" : "circle-x"
                                turning: icon === "loader"
                                fading: modelData.state === "waiting"
                                text: pd.gateText(modelData)
                                tint: stage ? stage.tint : modelData.ok ? Ui.ok : modelData.key === "advisor" || modelData.key === "draft" ? Ui.warn : Ui.bad
                                tip: modelData.detail || ""
                                maximumWidth: gates.width // (a single very long run name elides; the tip has it)
                                width: Math.min(Math.ceil(implicitWidth), maximumWidth) // (whole pixels: its clip cuts a fraction's border off)
                            }
                        }
                    }

                    // ---- the description, as the host renders it
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        SectionLabel { text: qsTr("Description") }
                        Item {
                            id: descBox
                            Layout.fillWidth: true
                            readonly property bool has: !!pd.pv && (pd.pv.description_html || "").trim() !== ""
                            readonly property real overflow: has ? Math.max(0, desc.pageHeight - height) : 0 // (past the cap the page scrolls itself)
                            readonly property int slack: 2 // (at a fractional scale the page can end over a pixel short of its height)
                            implicitHeight: has ? Math.max(60, Math.min(desc.pageHeight, 4000)) : empty.implicitHeight
                            Text { id: empty; visible: !parent.has; text: qsTr("No description"); color: Ui.muted; font.pixelSize: Ui.fontBody; textFormat: Text.PlainText }
                            SandboxView {
                                id: desc
                                objectName: "pullDescription"
                                visible: parent.has
                                anchors.fill: parent
                                kind: "pr"
                                backgroundColor: Ui.raised
                                source: parent.has ? pd.page(pd.pv.description_html) : ""
                                onLinkRequested: (url) => pd.pendingLink = url
                            }
                            FocusRing { target: desc; visible: Ui.keyedIn(desc, desc.Window.activeFocusItem) }
                            Item { // the wheel scrolls the page while it can, then the request
                                anchors.fill: parent
                                WheelHandler {
                                    id: wheel
                                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                                    onWheel: (e) => {
                                        const dy = -flick.travel(e)
                                        const y = desc.scrollPosition.y, over = descBox.overflow
                                        if (over > 0 && ((dy > 0 && y < over - descBox.slack) || (dy < 0 && y > 0.5))) {
                                            flick.cancelFlick()
                                            desc.runJavaScript("window.scrollBy(0," + Math.round(dy) + ")")
                                        } else
                                            flick.wheelBy(e, flick)
                                    }
                                }
                            }
                        }
                        Text {
                            objectName: "descContinues"
                            visible: descBox.overflow > descBox.slack
                            Layout.fillWidth: true
                            text: qsTr("The description is longer than its box: scroll over it to read the rest.")
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                        }
                    }

                    // ---- checks: the failing ones opened up
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        SectionLabel {
                            text: pd.runs.length === 0 ? qsTr("Checks") : qsTr("Checks · %1 of %2 passed on %3").arg(pd.passed.length).arg(pd.runs.length).arg(pd.short(pd.pv ? pd.pv.head_sha : ""))
                        }
                        Text {
                            visible: !!pd.pv && (pd.runs.length === 0 || !!pd.pv.checks.note)
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                            text: pd.pv && pd.pv.checks.note ? pd.pv.checks.note : pd.checksEmpty()
                            color: Ui.muted
                            font.pixelSize: Ui.fontBody
                        }
                        Text { // (how to fix it, where it shows)
                            objectName: "pullChecksFix"
                            visible: !!pd.pv && pd.pv.checks.state === "unknown" && pd.pv.kind !== "merge_request"
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                            text: qsTr("A GitHub App needs read access to Checks and Commit statuses: on GitHub, Settings → Developer settings → GitHub Apps → Permissions & events.")
                            color: Ui.muted
                            font.pixelSize: Ui.fontBody
                        }
                        Repeater {
                            model: pd.failing
                            delegate: SettingsCard {
                                id: fc
                                required property var modelData
                                objectName: "pullFailingCheck"
                                tone: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.06)
                                padding: 14
                                spacing: 10
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    Icon { name: "circle-x"; color: Ui.bad; size: 16 }
                                    Text { text: fc.modelData.name; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold; textFormat: Text.PlainText }
                                    Text {
                                        Layout.fillWidth: true
                                        text: fc.modelData.seconds ? qsTr("failed after %1").arg(pd.duration(fc.modelData.seconds)) : qsTr("failed")
                                        color: Ui.muted; font.pixelSize: Ui.fontBody; textFormat: Text.PlainText
                                    }
                                    PrimaryButton { visible: !!fc.modelData.url; quiet: true; flat: true; text: qsTr("Log"); trailingIcon: "external-link"; onClicked: backend.openLink(fc.modelData.url) }
                                }
                                Repeater {
                                    model: fc.modelData.annotations || []
                                    delegate: ColumnLayout {
                                        required property var modelData
                                        Layout.fillWidth: true
                                        spacing: 2
                                        Text { text: modelData.path + (modelData.line ? ":" + modelData.line : ""); color: Ui.link; font.family: Ui.mono; font.pixelSize: Ui.fontBody; textFormat: Text.PlainText }
                                        Text { Layout.fillWidth: true; text: modelData.message; wrapMode: Text.Wrap; color: Ui.text; font.pixelSize: Ui.fontBody; textFormat: Text.PlainText }
                                    }
                                }
                                Rectangle {
                                    visible: !!fc.modelData.log_tail
                                    Layout.fillWidth: true
                                    implicitHeight: Math.min(logText.implicitHeight + 16, 260)
                                    radius: Ui.rowCorner
                                    color: Ui.bg
                                    clip: true
                                    Flickable {
                                        id: logView
                                        objectName: "pullCheckLog"
                                        anchors.fill: parent
                                        anchors.margins: 8
                                        contentHeight: logText.implicitHeight
                                        contentY: Math.max(0, contentHeight - height) // (the end of the log is where it failed)
                                        clip: true
                                        boundsBehavior: Flickable.StopAtBounds
                                        WheelHandler { // the log while it can, then the page
                                            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                                            onWheel: (e) => flick.wheelBy(e, ((e.pixelDelta.y || e.angleDelta.y) < 0 ? logView.atYEnd : logView.atYBeginning) ? flick : logView)
                                        }
                                        Text { id: logText; width: parent.width; text: fc.modelData.log_tail || ""; wrapMode: Text.WrapAnywhere; color: Ui.text; font.family: Ui.mono; font.pixelSize: Ui.fontSmall; textFormat: Text.PlainText }
                                    }
                                }
                            }
                        }
                        SettingsCard {
                            bare: true
                            visible: pd.passed.length + pd.pending.length > 0
                            padding: 0
                            spacing: 0
                            Repeater {
                                model: pd.pending.concat(pd.passed)
                                delegate: RowLayout {
                                    required property var modelData
                                    Layout.fillWidth: true
                                    Layout.topMargin: 6
                                    Layout.bottomMargin: 6
                                    spacing: 10
                                    Icon { name: modelData.status === "pending" ? "loader" : "circle-check"; color: modelData.status === "pending" ? Ui.warn : Ui.ok; size: 14 }
                                    Text { Layout.fillWidth: true; text: modelData.name; elide: Text.ElideRight; color: Ui.text; font.pixelSize: Ui.fontBody; textFormat: Text.PlainText }
                                    Text { text: modelData.status === "pending" ? qsTr("running") : pd.duration(modelData.seconds); color: Ui.muted; font.pixelSize: Ui.fontSmall; textFormat: Text.PlainText }
                                }
                            }
                        }
                    }

                    // ---- reviews (their threads are in Comments)
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        SectionLabel {
                            text: {
                                const th = pd.pv ? (pd.pv.threads || []).length : 0
                                const parts = [qsTr("Reviews")]
                                if (th) parts.push(pd.pv.unresolved ? (pd.pv.unresolved === 1 ? qsTr("1 thread open") : qsTr("%1 threads open").arg(pd.pv.unresolved))
                                                                    : th === 1 ? qsTr("1 thread, resolved") : qsTr("%1 threads, resolved").arg(th))
                                return parts.join(" · ")
                            }
                        }
                        Text {
                            visible: !!pd.pv && (pd.pv.reviews || []).length === 0 && (pd.pv.threads || []).length === 0
                            text: pd.pv && pd.pv.threads_note ? pd.pv.threads_note : qsTr("No reviews yet")
                            color: Ui.muted; font.pixelSize: Ui.fontBody; textFormat: Text.PlainText
                        }
                        Repeater {
                            model: pd.pv ? pd.pv.reviews : []
                            delegate: RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                spacing: 8
                                Icon {
                                    name: modelData.state === "approved" ? "circle-check" : modelData.state === "changes_requested" ? "circle-x" : "message-square"
                                    color: modelData.state === "approved" ? Ui.ok : modelData.state === "changes_requested" ? Ui.bad : Ui.muted
                                    size: 16
                                }
                                Text {
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    textFormat: Text.PlainText
                                    color: Ui.text
                                    font.pixelSize: Ui.fontBody
                                    text: modelData.author + "  " + (modelData.state === "approved" ? qsTr("approved") : modelData.state === "changes_requested" ? qsTr("asked for changes")
                                                                     : modelData.state === "dismissed" ? qsTr("dismissed") : qsTr("commented"))
                                          + (modelData.body ? ": " + modelData.body : "")
                                }
                                Text { text: pd.ago(modelData.at); color: Ui.muted; font.pixelSize: Ui.fontSmall; textFormat: Text.PlainText }
                            }
                        }
                        PrimaryButton {
                            objectName: "pullOpenThreads"
                            visible: !!pd.pv && (pd.pv.threads || []).length > 0
                            quiet: true
                            text: pd.pv && pd.pv.unresolved === 1 ? qsTr("Read the open thread") : pd.pv && pd.pv.unresolved > 1 ? qsTr("Read the %1 open threads").arg(pd.pv.unresolved) : qsTr("Read the threads")
                            onClicked: pd.tab = "comments"
                        }
                    }

                    // ---- commits
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        SectionLabel { text: pd.commits.length === 1 ? qsTr("Commits · 1") : qsTr("Commits · %1, newest first").arg(pd.commits.length) }
                        SettingsCard {
                            bare: true
                            padding: 0
                            spacing: 0
                            Repeater {
                                model: pd.commits
                                delegate: RowLayout {
                                    required property var modelData
                                    required property int index
                                    Layout.fillWidth: true
                                    Layout.topMargin: 8
                                    Layout.bottomMargin: 8
                                    spacing: 12
                                    Text { text: pd.short(modelData.sha); color: modelData.sha === pd.pv.head_sha ? Ui.accentInk : Ui.link; font.family: Ui.mono; font.pixelSize: Ui.fontBody; textFormat: Text.PlainText }
                                    Text { Layout.fillWidth: true; text: modelData.title; elide: Text.ElideRight; color: Ui.text; font.pixelSize: Ui.fontBody; textFormat: Text.PlainText }
                                    Text {
                                        text: [modelData.author, pd.ago(modelData.at)].filter(x => x).join(" · ") + (modelData.sha === pd.pv.head_sha ? "  ·  " + qsTr("head") : "")
                                        color: Ui.muted; font.pixelSize: Ui.fontSmall; textFormat: Text.PlainText
                                    }
                                }
                            }
                        }
                    }

                    // ---- the agent that opened it
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        SectionLabel { text: qsTr("Agent") }
                        SettingsCard {
                            bare: true
                            padding: 0
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10
                                IconTile { icon: "bot"; size: 28; tint: Ui.agent }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text { Layout.fillWidth: true; text: pd.pv && pd.pv.agent.title ? pd.pv.agent.title : qsTr("An agent"); elide: Text.ElideRight; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold; textFormat: Text.PlainText }
                                    Text {
                                        Layout.fillWidth: true
                                        elide: Text.ElideRight
                                        textFormat: Text.PlainText
                                        color: Ui.muted
                                        font.pixelSize: Ui.fontBody
                                        text: {
                                            if (!pd.pv) return ""
                                            const a = pd.pv.agent
                                            const adv = { reviewed: qsTr("advisor reviewed"), running: qsTr("advisor reviewing"), missing: qsTr("no advisor review yet"), stale: qsTr("advisor reviewed an older commit") }[a.advisor] || ""
                                            const planner = (a.stages || []).find(s => s.stage === "planner") // (the tester's and reviewer's are in the gates)
                                            const plan = !planner ? "" : planner.state === "passed" ? qsTr("planned by the planner") : planner.state === "running" ? qsTr("planner at work") : qsTr("planner skipped")
                                            return [a.role, a.status, plan, adv].filter(x => x).join("  ·  ")
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // ---- the same work in the other repositories, in merge order
                    ColumnLayout {
                        Layout.fillWidth: true
                        visible: !!pd.pv && (pd.pv.related || []).length > 1
                        spacing: 8
                        SectionLabel { text: qsTr("Related · %1 requests, merge order: the project's repository order").arg(pd.pv ? (pd.pv.related || []).length : 0) }
                        SettingsCard {
                            padding: 0
                            spacing: 0
                            Repeater {
                                model: pd.pv ? pd.pv.related : []
                                delegate: Item {
                                    id: rr
                                    required property var modelData
                                    Layout.fillWidth: true
                                    implicitHeight: rl.implicitHeight + 16
                                    Rectangle { anchors.fill: parent; anchors.margins: 4; radius: Ui.rowCorner; color: rh.hovered && !rr.modelData.current ? Ui.lit : "transparent" }
                                    RowLayout {
                                        id: rl
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.leftMargin: 14
                                        anchors.rightMargin: 14
                                        spacing: 10
                                        Rectangle {
                                            width: 22; height: 22; radius: height / 2
                                            color: rr.modelData.current ? Ui.fillHot : Ui.raised
                                            Text { anchors.centerIn: parent; text: rr.modelData.order; color: rr.modelData.current ? Ui.strong : Ui.muted; font.pixelSize: Ui.fontSmall; font.weight: Font.DemiBold; textFormat: Text.PlainText }
                                        }
                                        Text { text: qsTr("%1 #%2").arg(rr.modelData.repo).arg(rr.modelData.number); color: Ui.strong; font.pixelSize: Ui.fontBody; textFormat: Text.PlainText }
                                        Text {
                                            Layout.fillWidth: true
                                            elide: Text.ElideRight
                                            text: (rr.modelData.current ? qsTr("this request") : rr.modelData.title) + "  ·  " + pd.short(rr.modelData.head_sha)
                                            color: Ui.muted; font.pixelSize: Ui.fontBody; textFormat: Text.PlainText
                                        }
                                        Chip {
                                            plain: true
                                            readonly property var look: rr.modelData.state === "open" ? Ui.checksLook(rr.modelData.checks || "unknown") : Ui.prLook(rr.modelData.state, false)
                                            text: look.text
                                            tint: look.tint
                                        }
                                    }
                                    HoverHandler { id: rh; cursorShape: rr.modelData.current ? Qt.ArrowCursor : Qt.PointingHandCursor }
                                    TapHandler { enabled: !rr.modelData.current; onTapped: pd.openOther(rr.modelData.repo, rr.modelData.number) }
                                    KeyPress { enabled: !rr.modelData.current; onPressed: pd.openOther(rr.modelData.repo, rr.modelData.number) }
                                }
                            }
                        }
                    }
                }
            }
            DiffFiles {
                id: changes
                objectName: "pullChanges"
                anchors.fill: parent
                visible: !!pd.pv && pd.tab === "changes"
                repo: pd.repo
                commit: pd.diffHead
                files: pd.diffFiles
                truncated: pd.hostReviews ? false : !!pd.branchRepo && !!pd.branchRepo.truncated
                reviewable: pd.reviewable
                drafts: pd.agentThread !== ""
                loading: pd.hostReviews ? pd.diffLoading : branch.loading
                error: pd.hostReviews ? pd.diffError : pd.branchRepo && pd.branchRepo.error ? pd.branchRepo.error : branch.error
                emptyText: pd.hostReviews ? qsTr("This request changes no files.")
                         : pd.open && pd.agentThread !== "" ? qsTr("The agent's branch has no changes to show.") : qsTr("Update the server to read this request's changes here.")
                note: pd.hostReviews && pd.diff && pd.diff.files_truncated ? qsTr("Only the first %1 files are listed: the rest are on GitHub/GitLab.").arg(pd.diffFiles.length) : pd.diffNote
                hostUrl: pd.pv ? pd.pv.url : ""
                onRetry: pd.loadDiff(true)
            }
            PullComments {
                id: comments
                objectName: "pullComments"
                anchors.fill: parent
                visible: !!pd.pv && pd.tab === "comments"
                pv: pd.pv
                draftKey: pd.draftKey
                canComment: pd.hostReviews
                canAsk: pd.agentThread !== ""
                busy: pd.posting
                error: pd.postError
                now: pd.now
                ago: pd.ago
                onComment: (text) => pd.comment(text)
                onAsk: (text) => pd.ask(text)
                onOpenLine: (path, line) => pd.openLine(path, "new", line, "")
            }
        }

        Rectangle { // a link in the description: only the user opens it
            Layout.fillWidth: true
            visible: pd.pendingLink !== ""
            implicitHeight: 48
            color: Ui.surface
            Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: Ui.line }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 10
                spacing: 8
                Text { Layout.fillWidth: true; text: pd.pendingLink; color: Ui.strong; font.pixelSize: Ui.fontBody; font.family: Ui.mono; elide: Text.ElideMiddle; textFormat: Text.PlainText }
                PrimaryButton { quiet: true; text: qsTr("Open in browser"); onClicked: { backend.openLink(pd.pendingLink); pd.pendingLink = "" } }
                IconButton { icon: "x"; tip: qsTr("Ignore"); onClicked: pd.pendingLink = "" }
            }
        }

        Rectangle { // the merge bar
            objectName: "mergeBar"
            Layout.fillWidth: true
            visible: !!pd.pv
            implicitHeight: mb.implicitHeight + 24
            color: Ui.surface
            Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: Ui.line }
            RowLayout {
                id: mb
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 16
                anchors.rightMargin: 12
                spacing: 10
                readonly property string mode: !pd.pv ? "" : pd.pv.state === "merged" ? "merged" : pd.pv.state !== "open" ? "closed"
                                              : pd.moved ? "moved" : pd.merging ? "merging" : !pd.pv.mergeable ? "blocked" : pd.confirming ? "confirm" : "ready"
                Icon {
                    name: mb.mode === "merged" || mb.mode === "confirm" ? "git-merge" : mb.mode === "ready" ? "shield-check" : mb.mode === "moved" ? "git-commit-horizontal" : mb.mode === "closed" ? "circle-x" : mb.mode === "merging" ? "loader" : "triangle-alert"
                    color: mb.mode === "merged" || mb.mode === "ready" || mb.mode === "confirm" ? Ui.ok : mb.mode === "moved" ? Ui.warn : mb.mode === "blocked" ? Ui.bad : Ui.muted
                    size: 18
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        objectName: "mergeBarText"
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        textFormat: Text.StyledText
                        color: Ui.text
                        font.pixelSize: Ui.fontBody
                        function code(s) { return "<font face=\"" + Ui.mono + "\" color=\"" + Ui.strong + "\">" + String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;") + "</font>" }
                        text: {
                            const p = pd.pv
                            if (!p) return ""
                            const esc = s => String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;")
                            switch (mb.mode) {
                            case "merged": return qsTr("Merged.") + " " + qsTr("%1 is on %2.").arg(code(pd.short(p.head_sha))).arg(esc(p.base))
                            case "closed": return qsTr("Closed without merging.")
                            case "moved": {
                                const c = pd.commits.length ? pd.commits[0] : null
                                return qsTr("New commit since you opened this: %1 → %2").arg(code(pd.short(pd.seen))).arg(code(pd.short(p.head_sha))) + (c ? " “" + esc(c.title) + "”" : "")
                            }
                            case "merging": return qsTr("Merging at %1…").arg(code(pd.short(p.head_sha)))
                            case "confirm": return qsTr("Merge #%1 into %2 at exactly %3?").arg(pd.number).arg(esc(p.base)).arg(code(pd.short(p.head_sha)))
                            case "ready": {
                                const n = pd.shownGates(p).filter(g => !pd.noChecks(p, g)).length
                                return (n === 1 ? qsTr("The gate is green. Merges exactly %1; refused if the branch moves.").arg(code(pd.short(p.head_sha)))
                                                : qsTr("All %1 gates green. Merges exactly %2; refused if the branch moves.").arg(n).arg(code(pd.short(p.head_sha))))
                            }
                            default: return qsTr("Can't merge yet: %1.").arg(esc(pd.blockers() || p.blocked || qsTr("a gate is red")))
                            }
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        visible: text !== ""
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        font.pixelSize: Ui.fontBody
                        color: pd.mergeError !== "" ? Ui.bad : Ui.muted
                        text: pd.mergeError !== "" ? pd.mergeError
                            : mb.mode === "moved" ? (pd.pv.checks.state === "pending" ? qsTr("Waiting for checks on %1. You merge what you've seen: look at the new commit first.").arg(pd.short(pd.pv.head_sha)) : qsTr("You merge what you've seen: look at the new commit first."))
                            : mb.mode === "confirm" ? qsTr("Pick how it merges. Nothing else merges with it.")
                            : mb.mode === "blocked" && pd.pv.agent.title ? qsTr("The agent on it: %1").arg(pd.pv.agent.title)
                            : ""
                    }
                }
                Segmented {
                    objectName: "mergeMethod"
                    visible: mb.mode === "confirm"
                    small: true
                    cellMin: 144
                    options: pd.methods
                    current: pd.method
                    onPicked: (k) => pd.method = k
                }
                PrimaryButton {
                    objectName: "reviewNewCommit"
                    visible: mb.mode === "moved"
                    text: qsTr("Review new commit")
                    onClicked: pd.reviewNew()
                }
                PrimaryButton {
                    objectName: "mergeCancel"
                    visible: mb.mode === "confirm"
                    quiet: true
                    text: qsTr("Cancel")
                    onClicked: pd.confirming = false
                }
                PrimaryButton {
                    objectName: "mergeButton"
                    visible: mb.mode === "ready" || mb.mode === "blocked" || mb.mode === "merging" || mb.mode === "moved" || mb.mode === "confirm"
                    enabled: pd.canMerge
                    busy: pd.merging
                    quiet: pd.tab !== "overview" && mb.mode !== "confirm" && mb.mode !== "merging" // (there the comment's own button leads)
                    icon: "git-merge"
                    text: mb.mode === "confirm" ? qsTr("Confirm merge")
                        : mb.mode === "ready" || mb.mode === "merging" ? pd.methodAt(pd.short(pd.pv ? pd.pv.head_sha : "")) : qsTr("Merge")
                    onClicked: {
                        if (mb.mode !== "confirm")
                            pd.confirming = true
                        else if (pd.confirmArmed)
                            pd.merge()
                    }
                }
            }
        }
    }

    function page(html) {
        const c = (x) => x.toString()
        return "<!doctype html><html><head><meta charset=\"utf-8\"><style>"
            + "html,body{margin:0;background:" + c(Ui.raised) + ";color:" + c(Ui.text) + ";font:13px/1.55 Inter,system-ui,sans-serif;overflow:hidden}"
            + "body{padding:0 0 8px}h1,h2,h3,h4{color:" + c(Ui.strong) + ";margin:1.1em 0 .4em;line-height:1.3}h1{font-size:1.35em}h2{font-size:1.15em}h3{font-size:1.05em}"
            + "body>:first-child{margin-top:0}a{color:" + c(Ui.link) + "}p,ul,ol{margin:.4em 0 .7em}li{margin:.15em 0}"
            + "code{font-family:" + Ui.mono + ";font-size:.9em;background:" + c(Ui.sidebar) + ";padding:.1em .35em;border-radius:" + Ui.thumbCorner + "px}"
            + "pre{background:" + c(Ui.sidebar) + ";padding:10px 12px;border-radius:" + Ui.rowCorner + "px;overflow:auto}pre code{padding:0;background:none}"
            + "img,video{max-width:100%;height:auto;border-radius:" + Ui.rowCorner + "px;border:1px solid " + c(Ui.line) + "}"
            + "blockquote{margin:.5em 0;padding:0 1em;border-left:3px solid " + c(Ui.line) + ";color:" + c(Ui.muted) + "}"
            + "table{border-collapse:collapse}td,th{border:1px solid " + c(Ui.line) + ";padding:4px 8px}hr{border:0;border-top:1px solid " + c(Ui.line) + "}"
            + "</style></head><body>" + html + "</body></html>"
    }
}
