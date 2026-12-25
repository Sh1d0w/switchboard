import QtQuick
import Switchboard
import QtQuick.Controls
import QtQuick.Layouts

// The Pull requests view (the dock's pill, large over the window): the project's pull and
// merge requests (agents' drafts, followed by Switchboard until they're merged), grouped by
// the agent that opened them. The coordinator's (openOnly) lists only the open ones. "This chat" shows the open chat's and its helpers' (theirs too), "Project" every
// request, the open chat's first. A row opens the request in
// full (PullDetail).
Item {
    id: pp
    objectName: "pullsPanel"
    property string scope: "chat" // chat | project
    property bool openOnly: false // the coordinator's: what's still open, not what's done
    signal closed()
    signal chatOpened() // a row or card opened its chat (the view over the window closes)
    property double now: Date.now()
    Timer { interval: 30000; running: pp.visible; repeat: true; triggeredOnStart: true; onTriggered: pp.now = Date.now() }

    // (backend.threads: a chat's parent can arrive after its requests. The strings change, and
    // so rebuild the list, only when a tree does: not on every status the sidebar hears of.)
    readonly property string root: backend.threadId
    readonly property string roots: (backend.threads, all.map(pr => backend.isUnder(pr.thread_id, pp.root) ? "1" : "0").join(""))
    function inTree(pr) { return pp.root !== "" && backend.isUnder(pr.thread_id, pp.root) }
    readonly property var all: !pp.visible ? [] : pp.openOnly ? backend.pulls.filter(pr => pr.state === "open") : backend.pulls
    readonly property var mine: (pp.roots, all.filter(pr => pp.inTree(pr)))
    readonly property bool scoped: scope === "chat" && root !== ""
    readonly property var shown: scoped ? mine : all
    // by helper: the open chat's own, then the rest of its tree, then the newest first (the list's order)
    readonly property var groups: {
        const out = [], at = {}
        for (const pr of pp.shown) {
            let g = at[pr.thread_id]
            if (!g) {
                g = at[pr.thread_id] = { thread: pr.thread_id, items: [], own: pr.thread_id === backend.threadId, tree: pp.inTree(pr), order: out.length }
                out.push(g)
            }
            g.items.push(pr)
        }
        out.sort((a, b) => (b.own - a.own) || (b.tree - a.tree) || (a.order - b.order))
        return out
    }
    readonly property int openCount: shown.filter(pr => pr.state === "open").length
    readonly property int mergedCount: shown.filter(pr => pr.state === "merged").length
    function who(id) { return (backend.threads, backend.chatTitle(id)) || qsTr("An agent") }
    // a chat the app knows (one gone with its project can't be opened)
    function checkedAgo(ms) {
        const s = (pp.now - ms) / 1000
        if (s < 45) return qsTr("checked just now")
        if (s < 3600) return qsTr("checked %1 min ago").arg(Math.max(1, Math.round(s / 60)))
        if (s < 86400) return qsTr("checked %1 h ago").arg(Math.round(s / 3600))
        return qsTr("checked %1").arg(new Date(ms).toLocaleDateString(Qt.locale(), Locale.ShortFormat))
    }
    function known(id) { return (backend.threads, backend.chatTitle(id) !== "") }
    property var detail: null // { repo, number }: the request opened in full
    readonly property bool detailed: detail !== null || branchRepo !== ""
    onDetailedChanged: if (!detailed && visible) forceActiveFocus() // (the one that had it is gone: else Esc closes nothing)
    // the open chat's commits that no request shows, per repository: read when the list shows
    property string branchRepo: "" // the one opened in full
    BranchChanges { id: committed; thread: pp.openOnly ? "" : backend.threadId }
    readonly property var loose: !pp.visible || pp.openOnly ? [] : committed.repos.filter(r => {
        const prs = backend.pulls.filter(pr => pr.thread_id === committed.thread && pr.repo === r.repo)
        if (prs.length && committed.loading) return false // (its head may be the older one)
        if (r.error) return prs.length === 0 && r.error !== "Nothing committed yet."
        return (r.files || []).length > 0 && !prs.some(pr => pr.head_sha === r.head)
    })
    // (a push, or a turn's end, changes what the branch has)
    readonly property string heads: backend.pulls.filter(pr => pr.thread_id === backend.threadId).map(pr => pr.repo + pr.head_sha).join()
    readonly property bool working: backend.thread.status === "running" || backend.thread.status === "starting"
    function reread() { if (visible && committed.known) committed.load() }
    onHeadsChanged: reread()
    onWorkingChanged: if (!working) reread()
    function openBranch(repo) { pp.detail = null; pp.branchRepo = repo }
    // a file:line chip in the chat: the request of that repository (the open one, else the last),
    // or the branch when it has none
    function openFor(repo) {
        const prs = backend.pulls.filter(pr => pr.thread_id === backend.threadId && pr.repo === repo)
        const pr = prs.find(p => p.state === "open") || prs.slice().sort((a, b) => b.number - a.number)[0]
        if (pr && backend.pullPreviewSupported) { if (!pp.detail || pp.detail.repo !== repo || pp.detail.number !== pr.number) openDetail(repo, pr.number) }
        else openBranch(repo)
    }
    function openDetail(repo, number) { pp.branchRepo = ""; pp.detail = { repo: repo, number: number } }
    onVisibleChanged: if (visible) committed.load(); else { detail = null; branchRepo = "" }

    Loader {
        anchors.fill: parent
        active: pp.detail !== null
        onLoaded: item.forceActiveFocus() // (else Esc goes to the dialog and closes it)
        sourceComponent: PullDetail {
            objectName: "pullDetail"
            repo: pp.detail.repo
            number: pp.detail.number
            row: pp.detail ? backend.pulls.find(p => p.repo === pp.detail.repo && p.number === pp.detail.number) || null : null // (another project's come later)
            onBack: pp.detail = null
            onClosed: pp.closed()
            onChatOpened: pp.chatOpened()
            onOpenOther: (repo, number) => pp.openDetail(repo, number)
            Keys.onEscapePressed: (e) => { if (!stepBack()) pp.detail = null; e.accepted = true }
        }
    }
    Loader {
        anchors.fill: parent
        active: pp.branchRepo !== ""
        onLoaded: item.forceActiveFocus()
        sourceComponent: BranchDetail {
            objectName: "branchDetail"
            repo: pp.branchRepo
            branch: committed
            onBack: pp.branchRepo = ""
            onClosed: pp.closed()
            Keys.onEscapePressed: (e) => { pp.branchRepo = ""; e.accepted = true }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        visible: !pp.detailed

        RowLayout { // what's shown, and which
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 10
            Layout.topMargin: 12
            Layout.bottomMargin: 4
            visible: pp.all.length > 0 || pp.loose.length > 0
            spacing: 8
            Text {
                objectName: "pullsSummary"
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: {
                    const parts = [pp.openCount === 1 ? qsTr("1 open") : qsTr("%1 open").arg(pp.openCount)]
                    if (pp.mergedCount > 0) parts.push(qsTr("%1 merged").arg(pp.mergedCount))
                    const rest = pp.shown.length - pp.openCount - pp.mergedCount
                    if (rest > 0) parts.push(qsTr("%1 closed").arg(rest))
                    return parts.join("  ·  ")
                }
                color: Ui.muted
                font.pixelSize: Ui.fontSmall + 1
            }
            Segmented {
                objectName: "pullsScope"
                visible: pp.root !== ""
                small: true
                options: [{ key: "chat", label: qsTr("This chat") }, { key: "project", label: qsTr("Project") }]
                cellMin: pp.width >= 440 ? 72 : 62
                current: pp.scope
                onPicked: (k) => pp.scope = k
            }
            IconButton {
                objectName: "pullsReload"
                icon: "refresh-cw"; iconSize: 14; tip: qsTr("Check again on GitHub/GitLab")
                enabled: !backend.pullsLoading
                onClicked: { backend.loadPulls(true); committed.load() }
                RotationAnimator on rotation { running: backend.pullsLoading; from: 0; to: 360; duration: 900; loops: Animation.Infinite; onStopped: if (target) target.rotation = 0 }
            }
        }

        ScrollView {
            id: scroller
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: pp.shown.length > 0 || pp.loose.length > 0
            contentWidth: availableWidth
            clip: true
            ColumnLayout {
                width: scroller.availableWidth
                spacing: 0
                Repeater {
                    // (keyed: a request's status arriving must not remake the rows under the pointer)
                    model: KeyedModel { key: "thread"; rows: pp.groups }
                    delegate: ColumnLayout {
                        id: grp
                        required property var modelData
                        required property int index
                        readonly property bool firstElsewhere: !pp.scoped && !modelData.tree && pp.root !== ""
                                                              && index > 0 && pp.groups[index - 1].tree
                        Layout.fillWidth: true
                        Layout.leftMargin: 14
                        Layout.rightMargin: 14
                        Layout.topMargin: index === 0 ? 8 : 0
                        Layout.bottomMargin: 14
                        spacing: 8

                        Text { // the project view: the open chat's tree, then the rest
                            visible: grp.firstElsewhere
                            Layout.topMargin: 6
                            textFormat: Text.PlainText
                            text: qsTr("Elsewhere in the project")
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall
                            font.weight: Font.Medium
                            font.capitalization: Font.AllUppercase
                            font.letterSpacing: 0.6
                        }
                        RowLayout { // the helper that opened them
                            Layout.fillWidth: true
                            spacing: 8
                            IconTile { icon: "bot"; size: 22; tint: Ui.agent }
                            Text {
                                objectName: "pullsHelper"
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: pp.who(grp.modelData.thread)
                                elide: Text.ElideRight
                                color: hh.hovered && pp.known(grp.modelData.thread) ? Ui.link : Ui.strong
                                font.pixelSize: Ui.fontBody
                                font.weight: Font.DemiBold
                                HoverHandler { id: hh; cursorShape: pp.known(grp.modelData.thread) ? Qt.PointingHandCursor : Qt.ArrowCursor }
                                TapHandler { enabled: pp.known(grp.modelData.thread); onTapped: { backend.selectThread(grp.modelData.thread); pp.chatOpened() } }
                            }
                            Text {
                                textFormat: Text.PlainText
                                visible: grp.modelData.thread === backend.threadId
                                text: qsTr("this chat")
                                color: Ui.muted
                                font.pixelSize: Ui.fontSmall
                            }
                        }
                        SettingsCard {
                            padding: 0
                            spacing: 0
                            Repeater {
                                model: KeyedModel { key: "repo,number"; rows: grp.modelData.items }
                                delegate: Item {
                                    id: rowItem
                                    objectName: "pullRow"
                                    required property var modelData
                                    required property int index
                                    readonly property var look: Ui.prLook(modelData.state, !!modelData.draft)
                                    readonly property bool open: (modelData.state || "open") === "open"
                                    readonly property bool watched: (modelData.checked || 0) > 0 || !!modelData.watched
                                    // one chip: what most needs a look, else the state
                                    readonly property var status: open && modelData.conflict ? { text: qsTr("Conflicts"), icon: "triangle-alert", tint: Ui.bad, filled: false }
                                                                : open && modelData.changes_requested ? { text: qsTr("Changes requested"), icon: "message-square-diff", tint: Ui.warn, filled: false }
                                                                : { text: look.text, icon: "", tint: look.tint, filled: true }
                                    readonly property var facts: {
                                        const out = []
                                        if (open) out.push(watched ? Ui.checksLook(modelData.checks || "unknown").text : qsTr("not checked yet"))
                                        if ((modelData.reviews || 0) > 0) out.push(modelData.reviews === 1 ? qsTr("1 review") : qsTr("%1 reviews").arg(modelData.reviews))
                                        return out
                                    }
                                    readonly property string tip: {
                                        const out = []
                                        if (modelData.branch) out.push(modelData.branch + " → " + (modelData.base || ""))
                                        if (open && watched) out.push(pp.checkedAgo(modelData.checked))
                                        if (open && watched && (modelData.checks || "unknown") === "unknown")
                                            out.push(modelData.kind === "merge_request" ? qsTr("Switchboard can't read this request's pipeline.")
                                                     : qsTr("Switchboard can't read this request's checks: the GitHub App needs the Checks and Commit statuses read permissions."))
                                        return out.filter(x => x).join("\n")
                                    }
                                    Layout.fillWidth: true
                                    implicitHeight: lr.implicitHeight
                                    Rectangle {
                                        anchors.fill: parent
                                        anchors.margins: 3
                                        anchors.topMargin: rowItem.index > 0 ? 4 : 3
                                        radius: Math.max(Ui.smallRadius, 6)
                                        color: lr.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.6) : "transparent"
                                        Behavior on color { ColorAnimation { duration: Ui.fast } }
                                    }
                                    SettingsListRow {
                                        id: lr
                                        width: parent.width
                                        divider: rowItem.index > 0
                                        inset: 14
                                        title: rowItem.modelData.title || qsTr("Untitled request")
                                        subtitle: [qsTr("%1 #%2").arg(rowItem.modelData.repo).arg(rowItem.modelData.number)].concat(rowItem.facts).join("  ·  ")
                                        leadingWidth: 24
                                        leading: Icon { name: rowItem.look.icon; color: rowItem.look.tint; size: 18 }
                                        metaWidth: chip.implicitWidth
                                        meta: Chip {
                                            id: chip
                                            objectName: "pullChip"
                                            filled: rowItem.status.filled
                                            icon: rowItem.status.icon
                                            text: rowItem.status.text
                                            tint: rowItem.status.tint
                                            ink: Ui.light ? Ui.ink(tint) : filled ? Qt.lighter(tint, 1.15) : tint
                                        }
                                        actionsWidth: lr.hovered ? 84 : 0 // (the chip keeps the row's edge until the actions show)
                                        actions: [
                                            CopyButton {
                                                objectName: "pullCopyLink"
                                                visible: lr.hovered && !!rowItem.modelData.url
                                                text: rowItem.modelData.url || ""
                                                icon: "link"; word: qsTr("Copy link")
                                            },
                                            IconButton {
                                                objectName: "pullOpenBrowser"
                                                visible: lr.hovered && !!rowItem.modelData.url
                                                icon: "external-link"
                                                tip: qsTr("Open on GitHub/GitLab")
                                                onClicked: backend.openLink(rowItem.modelData.url)
                                            },
                                            IconButton {
                                                objectName: "pullOpenChat"
                                                visible: lr.hovered && pp.known(rowItem.modelData.thread_id)
                                                icon: "message-square"
                                                tip: qsTr("Open the agent's chat") // (static: a tooltip may render rich text)
                                                onClicked: { backend.selectThread(rowItem.modelData.thread_id); pp.chatOpened() }
                                            }
                                        ]
                                    }
                                    ToolTip.visible: lr.hovered && rowItem.tip !== ""
                                    ToolTip.text: rowItem.tip
                                    ToolTip.delay: 600
                                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                                    TapHandler {
                                        onTapped: backend.pullPreviewSupported ? pp.openDetail(rowItem.modelData.repo, rowItem.modelData.number)
                                                                               : rowItem.modelData.url && backend.openLink(rowItem.modelData.url)
                                    }
                                }
                            }
                        }
                    }
                }
                Text { // (the server lists the open ones and the latest others, not the whole history)
                    objectName: "pullsWindow"
                    visible: pp.openCount < pp.shown.length
                    Layout.fillWidth: true
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    Layout.bottomMargin: 14
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("Merged and closed requests stay here for a week (the latest 20).")
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                }
                ColumnLayout { // what the chat committed that no request shows
                    visible: pp.loose.length > 0
                    Layout.fillWidth: true
                    Layout.leftMargin: 14
                    Layout.rightMargin: 14
                    Layout.topMargin: 8
                    Layout.bottomMargin: 18
                    spacing: 8
                    Text {
                        textFormat: Text.PlainText
                        text: qsTr("On this chat's branch")
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                        font.weight: Font.Medium
                        font.capitalization: Font.AllUppercase
                        font.letterSpacing: 0.6
                    }
                    SettingsCard {
                        padding: 0
                        spacing: 0
                        Repeater {
                            model: KeyedModel { key: "repo"; rows: pp.loose }
                            delegate: Item {
                                id: looseRow
                                objectName: "branchRow"
                                required property var modelData
                                required property int index
                                Layout.fillWidth: true
                                implicitHeight: br.implicitHeight
                                Rectangle {
                                    anchors.fill: parent
                                    anchors.margins: 3
                                    radius: Math.max(Ui.smallRadius, 6)
                                    color: br.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.6) : "transparent"
                                }
                                SettingsListRow {
                                    id: br
                                    width: parent.width
                                    divider: looseRow.index > 0
                                    inset: 14
                                    title: looseRow.modelData.repo
                                    subtitle: {
                                        const r = looseRow.modelData, files = r.files || [], n = (r.commits || []).length
                                        if (r.error) return r.error
                                        let a = 0, d = 0
                                        for (const f of files) if (f.added >= 0) { a += f.added; d += f.removed }
                                        return [n === 1 ? qsTr("1 commit") : qsTr("%1 commits").arg(n),
                                                files.length === 1 ? qsTr("1 file") : qsTr("%1 files").arg(files.length), "+" + a + " −" + d].join("  ·  ")
                                    }
                                    leadingWidth: 24
                                    leading: Icon { name: looseRow.modelData.error ? "triangle-alert" : "git-commit-horizontal"; color: looseRow.modelData.error ? Ui.warn : Ui.muted; size: 18 }
                                }
                                HoverHandler { cursorShape: Qt.PointingHandCursor }
                                TapHandler { onTapped: pp.openBranch(looseRow.modelData.repo) }
                            }
                        }
                    }
                }
            }
        }

        Item { // nothing (here) yet
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: pp.shown.length === 0 && pp.loose.length === 0
            EmptyState {
                objectName: "pullsEmpty"
                anchors.centerIn: parent
                width: Math.min(parent.width - 48, 380)
                icon: "git-pull-request"
                title: pp.openOnly ? (pp.all.length > 0 ? qsTr("None open from this chat's agents") : qsTr("No open pull requests"))
                     : pp.all.length > 0 ? qsTr("None from this chat lately") : qsTr("No pull requests yet")
                text: pp.openOnly ? (pp.all.length > 0 ? qsTr("Others in the project have open requests.") : qsTr("Agents open a draft when their work is ready, and Switchboard follows it until it's merged."))
                    : pp.all.length > 0 ? qsTr("This chat's agents have no open or recently closed request. Others in the project have.")
                                        : qsTr("Agents open a draft when their work is ready, and Switchboard follows it until it's merged.")
                actionText: pp.all.length > 0 ? (pp.all.length === 1 ? (pp.openOnly ? qsTr("Show the project's open request") : qsTr("Show the project's request"))
                                                                      : (pp.openOnly ? qsTr("Show the project's %1 open requests") : qsTr("Show the project's %1 requests")).arg(pp.all.length)) : ""
                actionIcon: "git-pull-request"
                onAction: pp.scope = "project"
            }
        }
    }
}
