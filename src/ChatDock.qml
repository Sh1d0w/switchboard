import QtQuick
import QtQuick.Controls

// The chat's views as icon pills in its header's row; the coordinator's counts only open PRs.
//   ChatDock { lean: …; openTab: "pulls"; onInspect: (tab) => … }
Item {
    id: dock
    objectName: "chatDock"
    property bool lean: false     // the coordinator
    property string openTab: ""   // the view showing ("" none)
    signal inspect(string tab)
    implicitWidth: row.width
    implicitHeight: 28

    // ---- what the pills show ----
    // this chat's tree's requests (backend.threads: a chat's parent can arrive after its
    // requests; the string changes only when a tree does, not on every status)
    readonly property string root: backend.threadId
    readonly property string roots: (backend.threads, backend.pulls.map(pr => backend.isUnder(pr.thread_id, dock.root) ? "1" : "0").join(""))
    readonly property var tree: (roots, backend.pulls.filter(pr => dock.root !== "" && backend.isUnder(pr.thread_id, dock.root)))
    readonly property var opens: tree.filter(pr => pr.state === "open")
    readonly property var merged: tree.filter(pr => pr.state === "merged")
    readonly property var closed: tree.filter(pr => pr.state === "closed")
    readonly property int elsewhere: Math.max(0, backend.openPulls - opens.length)
    // the open requests elsewhere in the project that need someone (not counted on the pill,
    // but their trouble shows on it, and the tip says which)
    readonly property var troubledElsewhere: (roots, backend.pulls.filter(pr => pr.state === "open" && Ui.prTrouble(pr) && !(dock.root !== "" && backend.isUnder(pr.thread_id, dock.root))))
    readonly property int drafts: lean || Review.tid !== backend.threadId ? 0 : Review.drafts.length // review comments not sent yet
    // the artifacts the pill counts: an agent's (or a plain chat's) own, made in its chat, as
    // the server's ?chat= counts them; the coordinator and the main chat count the whole
    // project's (Backend::artifactScopeOf has the rule; ArtifactViewer lists the same)
    readonly property bool wholeProject: backend.artifactScope === ""
    readonly property int artifactCount: wholeProject ? backend.artifactsTotal : backend.chatArtifactsTotal

    function worstGlyph(list) {
        let worst = null
        for (const pr of list) {
            const g = Ui.prGlyph(pr)
            if (g && (!worst || g.rank > worst.rank)) worst = g
        }
        return worst
    }
    readonly property bool trouble: opens.some(pr => Ui.prTrouble(pr))

    // {parts, dim} of a pill at a form (see DockChip for the parts)
    function look(key, level, bare = false) { // (bare: the floor form — the PR pill keeps icon and count alone)
        if (key === "pulls") {
            const words = level < 2 && !bare
            // the glyph for trouble elsewhere, when the chat's own requests show none
            // (the coordinator's: the red alert, as for its own)
            const elsewhereGlyph = troubledElsewhere.length === 0 || trouble ? null
                                 : lean ? { icon: "triangle-alert", size: 13, tint: Ui.bad } : worstGlyph(troubledElsewhere)
            if (opens.length > 0) {
                if (lean) {
                    const parts = [{ icon: "git-pull-request" }]
                    if (words) parts.push({ text: qsTr("Pull requests") })
                    parts.push({ text: String(opens.length), kind: "num" })
                    if (trouble || troubledElsewhere.length > 0) parts.push({ icon: "triangle-alert", size: 13, tint: Ui.bad })
                    return { parts: parts, dim: false }
                }
                if (opens.length === 1) {
                    const pr = opens[0], l = Ui.prLook("open", !!pr.draft)
                    const parts = [pr.draft ? { icon: l.icon } : { icon: l.icon, tint: l.tint }]
                    if (pr.draft && words) parts.push({ text: l.text })
                    parts.push({ text: "#" + pr.number, kind: "num" })
                    const g = Ui.prGlyph(pr)
                    if (g) parts.push(g)
                    if (elsewhereGlyph) parts.push(elsewhereGlyph)
                    return { parts: parts, dim: false }
                }
                const parts = [{ icon: "git-pull-request" }, { text: words ? qsTr("%1 open").arg(opens.length) : String(opens.length) }]
                const g = worstGlyph(opens)
                if (g) parts.push(g)
                if (elsewhereGlyph) parts.push(elsewhereGlyph)
                return { parts: parts, dim: false }
            }
            if (merged.length > 0 && !lean) {
                const parts = [{ icon: "git-merge", tint: Ui.agent }]
                if (merged.length === 1) {
                    if (words) parts.push({ text: qsTr("Merged") })
                    parts.push({ text: "#" + merged[0].number, kind: "num" })
                } else {
                    parts.push({ text: words ? qsTr("%1 merged").arg(merged.length) : String(merged.length) })
                }
                if (elsewhereGlyph) parts.push(elsewhereGlyph)
                return { parts: parts, dim: false }
            }
            if (closed.length > 0 && !lean) {
                const parts = [{ icon: "git-pull-request-closed" }]
                if (closed.length === 1) {
                    if (words) parts.push({ text: qsTr("Closed") })
                    parts.push({ text: "#" + closed[0].number, kind: "num" })
                } else {
                    parts.push({ text: words ? qsTr("%1 closed").arg(closed.length) : String(closed.length) })
                }
                if (elsewhereGlyph) parts.push(elsewhereGlyph)
                return { parts: parts, dim: !elsewhereGlyph }
            }
            const parts = [{ icon: "git-pull-request" }]
            if (words) parts.push({ text: lean ? qsTr("Pull requests") : qsTr("No PR") })
            if (elsewhereGlyph) parts.push(elsewhereGlyph)
            return { parts: parts, dim: !elsewhereGlyph }
        }
        if (key === "artifacts") {
            const n = artifactCount, parts = [{ icon: "layers" }]
            if (level < 1) parts.push({ text: qsTr("Artifacts") })
            if (n > 0) parts.push({ text: String(n), kind: "num" })
            return { parts: parts, dim: n === 0 }
        }
        if (key === "tools") return toolsChip.look(level)
        if (key === "memory")
            return { parts: level < 1 ? [{ icon: "book-open" }, { text: qsTr("Memory") }] : [{ icon: "book-open" }], dim: false }
        return { parts: level < 1 ? [{ icon: "wand-sparkles" }, { text: qsTr("Skills") }] : [{ icon: "wand-sparkles" }], dim: false } // skills
    }

    // one line: the count, and what needs a look (a click has the list)
    function tipFor(key) {
        if (key === "pulls") {
            const parts = []
            if (opens.length > 0) {
                parts.push(opens.length === 1 ? qsTr("1 open pull request") : qsTr("%1 open pull requests").arg(opens.length))
                const failing = opens.filter(p => p.checks === "failing").length, conflicts = opens.filter(p => p.conflict).length
                const changes = opens.filter(p => p.changes_requested).length
                if (failing) parts.push(qsTr("%1 failing").arg(failing))
                if (conflicts) parts.push(conflicts === 1 ? qsTr("1 conflict") : qsTr("%1 conflicts").arg(conflicts))
                if (changes) parts.push(changes === 1 ? qsTr("1 with changes requested") : qsTr("%1 with changes requested").arg(changes))
            } else {
                parts.push(qsTr("No open pull requests"))
            }
            if (troubledElsewhere.length > 0 && !trouble)
                parts.push(troubledElsewhere.length === 1 ? qsTr("1 elsewhere needs attention") : qsTr("%1 elsewhere need attention").arg(troubledElsewhere.length))
            else if (elsewhere > 0 && opens.length === 0) parts.push(qsTr("%1 open elsewhere").arg(elsewhere))
            if (drafts > 0) parts.push(drafts === 1 ? qsTr("1 comment not sent") : qsTr("%1 comments not sent").arg(drafts))
            return parts.join(" · ")
        }
        if (key === "artifacts") {
            const n = artifactCount
            if (!wholeProject) return n === 0 ? qsTr("No artifacts from this chat yet") : n === 1 ? qsTr("1 artifact from this chat") : qsTr("%1 artifacts from this chat").arg(n)
            return n === 0 ? qsTr("No artifacts in this project yet") : n === 1 ? qsTr("1 artifact in this project") : qsTr("%1 artifacts in this project").arg(n)
        }
        return key === "memory" ? qsTr("Memory") : qsTr("Skills")
    }

    // In the header's row: icons with their counts (Pull requests, Artifacts); the
    // shared views (Memory, Skills, Connected tools) are in the ••• menu and their shortcuts.
    readonly property int level: 3
    readonly property bool bare: true
    // the tools for the header's ••• menu (its Connected tools row; the chip loads them either way)
    property alias toolsServers: toolsChip.servers
    property alias toolsOffline: toolsChip.offline
    // What the header's ••• menu shows of these views: the pills' own state, read here once so
    // the menu's rows can't drift from the pills. A tool that can't be reached is red, one that
    // needs signing in yellow (ConnectedToolsChip.look); the requests' trouble takes the worst
    // glyph's colour, as the pill does (the coordinator's: always red).
    readonly property bool pullTrouble: trouble || troubledElsewhere.length > 0
    readonly property color pullTroubleTint: {
        if (lean) return Ui.bad
        const g = trouble ? worstGlyph(opens) : worstGlyph(troubledElsewhere) // (as the pill: elsewhere's only when its own show none)
        return g ? g.tint : Ui.bad
    }
    readonly property bool toolTrouble: !toolsChip.offline && toolsChip.troubled.length > 0
    readonly property color toolTroubleTint: toolsChip.unreachable ? Ui.bad : Ui.warn

    // no colour animations while a chat is switched
    property bool quiet: false
    Connections {
        target: backend
        function onThreadSelected() { dock.quiet = true; Qt.callLater(() => { dock.quiet = false }) }
    }
    Row {
        id: row
        anchors.verticalCenter: parent.verticalCenter
        spacing: 4

        DockChip {
            objectName: "dockPulls"
            owner: dock
            flat: true
            readonly property var form: dock.look("pulls", dock.level, dock.bare)
            parts: dock.drafts === 0 ? form.parts : form.parts.concat([{ icon: "message-square-diff", size: 13, tint: Ui.warn }, { text: String(dock.drafts), kind: "num", tint: Ui.warn }])
            dim: form.dim && dock.drafts === 0
            active: dock.openTab === "pulls"
            animate: !dock.quiet
            name: dock.opens.length > 0 ? qsTr("Pull requests, %1 open").arg(dock.opens.length) : qsTr("Pull requests")
            tip: dock.tipFor("pulls")
            onClicked: dock.inspect("pulls")
        }
        DockChip {
            objectName: "dockArtifacts"
            owner: dock
            flat: true
            readonly property var form: dock.look("artifacts", dock.level)
            parts: form.parts
            dim: form.dim
            active: dock.openTab === "artifacts"
            animate: !dock.quiet
            name: qsTr("Artifacts, %1").arg(dock.artifactCount)
            tip: dock.tipFor("artifacts")
            onClicked: dock.inspect("artifacts")
        }
    }
    ConnectedToolsChip { id: toolsChip; visible: false } // (its state, for the ••• menu's Connected tools row)
}
