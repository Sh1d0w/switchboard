import QtQuick
import QtQuick.Controls

// The chat dock: a row of pills under the chat's header, each with its live state. The left
// group is this chat's work (its changes and pull requests), the right the project's shared
// things (artifacts, memory, skills, connected tools; in an agent's chat, Artifacts are the ones made
// there). A pill opens its view large over the window (the pill of the view showing is marked);
// Tools lists the project's connected tools under itself (ConnectedToolsChip). The coordinator changes no code: no Changes, and its pull
// requests pill counts only the open ones (what's merged or closed is done with).
// Narrow, the pills drop words (measured, not at fixed widths), most expendable first:
//   0 everything · 1 Artifacts, Memory, Skills, Tools: icon (and count) · 2 Changes drops "files",
//   the PR pill its state word · 3 Changes drops its +/− (the tooltip keeps them).
// The file count, the PR number and the trouble glyph always stay.
//   ChatDock { lean: …; openTab: "pulls"; onInspect: (tab) => … }
Item {
    id: dock
    objectName: "chatDock"
    property bool lean: false     // the coordinator (no Changes)
    property string openTab: ""   // the view showing ("" none)
    property int leftPad: 24
    property int rightPad: 16
    property int endRoom: 0       // kept free at the row's end (the chat's plan pill sits there)
    signal inspect(string tab)
    implicitHeight: 34
    clip: true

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
    readonly property int drafts: Review.drafts.length
    // the artifacts the pill counts: an agent's (or a plain chat's) own, made in its chat, as
    // the server's ?chat= counts them; the coordinator and the main chat count the whole
    // project's (Backend::artifactScopeOf has the rule; ArtifactViewer lists the same)
    readonly property bool wholeProject: backend.artifactScope === ""
    readonly property int artifactCount: wholeProject ? backend.artifactsTotal : backend.chatArtifactsTotal
    readonly property bool working: backend.thread.status === "running" || backend.thread.status === "starting"

    function worstGlyph(list) {
        let worst = null
        for (const pr of list) {
            const g = Ui.prGlyph(pr)
            if (g && (!worst || g.rank > worst.rank)) worst = g
        }
        return worst
    }
    readonly property bool trouble: opens.some(pr => Ui.prTrouble(pr))
    function prLine(pr) { // portal #42 · Draft · Checks failing · Conflicts
        const out = [pr.repo + " #" + pr.number, Ui.prLook(pr.state || "open", !!pr.draft).text]
        if (pr.state === "open") {
            if (pr.checks === "passing" || pr.checks === "failing" || pr.checks === "pending") out.push(Ui.checksLook(pr.checks).text)
            if (pr.conflict) out.push(qsTr("Conflicts"))
            if (pr.changes_requested) out.push(qsTr("Changes requested"))
        }
        return out.join(" · ")
    }
    function filesText(n) { return n === 1 ? qsTr("1 file") : qsTr("%1 files").arg(n) }

    // {parts, dim} of a pill at a form (see DockChip for the parts)
    function look(key, level, bare = false) { // (bare: the floor form — the PR pill keeps icon and count alone)
        if (key === "changes") {
            const s = Changes.summary, parts = [{ icon: "git-compare" }]
            let dim = false
            // (a failed read with numbers read before: those, and a warning)
            const issue = s.issue || Changes.stale
            if (!Changes.known) {
                if (level < 3) parts.push({ text: qsTr("Changes") })
            } else if (Changes.error !== "" && !Changes.stale) { // (failed, nothing read before)
                if (level < 3) parts.push({ text: qsTr("Changes") })
                parts.push({ icon: "triangle-alert", size: 13, tint: Ui.warn })
            } else if (s.files > 0) {
                parts.push(level < 2 ? { text: filesText(s.files) } : { text: String(s.files) })
                if (s.lines && level < 3) parts.push({ text: "+" + s.added, kind: "plus" }, { text: "−" + s.removed, kind: "minus" })
                if (issue) parts.push({ icon: "triangle-alert", size: 13, tint: Ui.warn })
            } else {
                if (level < 3) parts.push({ text: qsTr("Changes") })
                if (issue) parts.push({ icon: "triangle-alert", size: 13, tint: Ui.warn })
                else dim = true
            }
            if (drafts > 0) parts.push({ icon: "message-square-diff", size: 13, tint: Ui.warn }, { text: String(drafts), kind: "num", tint: Ui.warn })
            return { parts: parts, dim: dim }
        }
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

    // the name, the detail and the shortcut (in the compact forms the only label)
    function tipFor(key) {
        if (key === "changes") {
            const s = Changes.summary, lines = []
            if (Changes.stale)
                lines.push(qsTr("Couldn't read the changes again: %1 As read at %2:").arg(Changes.error.replace(/\.?$/, ".")).arg(Qt.formatTime(new Date(Changes.readAt), "hh:mm")))
            if (!Changes.known)
                lines.push(qsTr("Changes on this chat's branch"))
            else if (Changes.error !== "" && !Changes.stale)
                lines.push(qsTr("Changes: couldn't read them. %1").arg(Changes.error))
            else if (s.files > 0) {
                lines.push(qsTr("Changes: %1").arg(filesText(s.files)) + (s.lines ? "  +" + s.added + " −" + s.removed : ""))
                if (s.repos.length > 1)
                    for (const r of s.repos)
                        lines.push(r.repo + ": " + (r.error && r.files === 0 ? r.error : filesText(r.files) + (r.lines ? "  +" + r.added + " −" + r.removed : "")))
                else if (s.issue)
                    lines.push(s.issue)
            } else {
                lines.push(qsTr("Changes: %1").arg(
                    s.issue ? s.issue
                    : s.repos.length === 0 ? qsTr("This project has no repositories, or the chat hasn't started yet.")
                    : s.nothingCommitted ? qsTr("Nothing committed yet. Changes show here once the agent commits on its branch.")
                    : qsTr("No changes compared with %1.").arg(s.base || qsTr("the default branch"))))
            }
            if (drafts > 0)
                lines.push(drafts === 1 ? qsTr("1 comment in your review, not sent yet") : qsTr("%1 comments in your review, not sent yet").arg(drafts))
            if (working) lines.push(qsTr("Updated after each turn."))
            lines.push(qsTr("(Ctrl+Shift+D)"))
            return lines.join("\n")
        }
        if (key === "pulls") {
            const lines = [lean ? qsTr("Pull requests from this chat's agents") : qsTr("Pull requests from this chat")]
            const shown = opens.length > 0 || lean ? opens : merged.length > 0 ? merged.slice(0, 3) : closed.slice(0, 3)
            for (const pr of shown) lines.push(prLine(pr))
            if (lean && opens.length === 0)
                lines.push(elsewhere > 0 ? (elsewhere === 1 ? qsTr("None open from this chat's agents. 1 open elsewhere in the project.")
                                                            : qsTr("None open from this chat's agents. %1 open elsewhere in the project.").arg(elsewhere))
                                         : qsTr("None open. Agents open a draft when their work is ready."))
            else if (tree.length === 0)
                lines.push(elsewhere > 0 ? (elsewhere === 1 ? qsTr("None from this chat. 1 open elsewhere in the project.")
                                                            : qsTr("None from this chat. %1 open elsewhere in the project.").arg(elsewhere))
                                         : qsTr("No pull request yet. Agents open a draft when their work is ready."))
            else if (elsewhere > 0)
                lines.push(elsewhere === 1 ? qsTr("1 open elsewhere in the project") : qsTr("%1 open elsewhere in the project").arg(elsewhere))
            if (troubledElsewhere.length > 0) {
                lines.push(qsTr("Needs attention elsewhere in the project:"))
                for (const pr of troubledElsewhere.slice(0, 3)) lines.push(prLine(pr))
                if (troubledElsewhere.length > 3) lines.push(qsTr("and %1 more").arg(troubledElsewhere.length - 3))
            }
            lines.push(qsTr("(Ctrl+Shift+P)"))
            return lines.join("\n")
        }
        if (key === "artifacts") {
            const n = artifactCount
            if (!wholeProject)
                return (n === 0 ? qsTr("Artifacts: none made in this chat yet (Ctrl+Shift+A).")
                      : n === 1 ? qsTr("Artifacts: 1 made in this chat (Ctrl+Shift+A).")
                      : qsTr("Artifacts: %1 made in this chat (Ctrl+Shift+A).").arg(n)) + " " + qsTr("The whole project's, to search and delete: Ctrl+Shift+F")
            return (n === 0 ? qsTr("Artifacts: none in the project yet (Ctrl+Shift+A).")
                  : n === 1 ? qsTr("Artifacts: 1 in the project (Ctrl+Shift+A).")
                  : qsTr("Artifacts: %1 in the project (Ctrl+Shift+A).").arg(n)) + " " + qsTr("Search and delete: Ctrl+Shift+F")
        }
        if (key === "memory") return qsTr("Project memory: rules, facts and notes agents read (Ctrl+Shift+M)")
        return qsTr("Skills: run one with /name (Ctrl+Shift+K)")
    }

    // ---- the form that fits: the first whose pills fit the room there is ----
    readonly property var keys: lean ? ["pulls", "artifacts", "memory", "skills", "tools"] : ["changes", "pulls", "artifacts", "memory", "skills", "tools"]
    function need(level) {
        let w = 9 + row.spacing * keys.length // (the divider, and the gaps around every pill)
        for (const k of keys) w += probe.measure(look(k, level).parts)
        return w
    }
    readonly property real room: width - endRoom - leftPad - rightPad
    readonly property int level: {
        for (let l = 0; l < 3; ++l)
            if (need(l) <= room) return l
        return 3
    }
    // At the floor with the plan's pill docked: the shared views leave for the ••• menu; the
    // chat's own pills and the PR count stay.
    readonly property bool bare: endRoom > 0 && level >= 1 && width < 660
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
    DockChip { id: probe; visible: false } // (measures)
    onLevelChanged: Qt.callLater(scroller.home)

    // no colour animations while a chat is switched
    property bool quiet: false
    Connections {
        target: backend
        function onThreadSelected() { dock.quiet = true; Qt.callLater(() => { dock.quiet = false; scroller.home() }) }
    }
    // new numbers at a turn's end, the panel closed: the Changes pill's border lights up once
    property string seenFor: "" // the chat, and its numbers as last shown
    property string seenKey: ""
    Connections {
        target: Changes
        function onUpdated(t) {
            if (t !== backend.threadId || dock.lean) return
            const s = Changes.summary, key = Changes.known && (Changes.error === "" || Changes.stale) ? s.files + "/" + s.added + "/" + s.removed : ""
            if (Changes.afterTurn && dock.seenFor === t && dock.seenKey !== key && key !== "" && dock.openTab === "") changesChip.flash()
            // (a turn ended and its read hasn't come: an answer to a read already out shows its
            //  numbers, but the comparison waits for the read after the turn)
            if (dock.seenFor === t && Changes.turnEnded[t] !== undefined && !Changes.afterTurn) return
            dock.seenFor = t
            dock.seenKey = key
        }
    }

    // Narrower than even the last form (a small window with the sidebar and the panel open):
    // the row scrolls sideways (a wheel too), and a fade at its end says there's more.
    Flickable {
        id: scroller
        objectName: "dockScroller"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.rightMargin: dock.endRoom // (mirrored: the left)
        height: 26
        contentWidth: Math.max(width, row.width + dock.leftPad + dock.rightPad)
        contentHeight: 26
        interactive: contentWidth > width + 0.5
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        // (at the start: the left, or the right in a right-to-left language)
        // Back at the start when the chat or the dock's form changes; otherwise a scrolled row
        // stays where it is as numbers change (kept in range). Right to left the start is the
        // right end: a row there stays there as it grows.
        readonly property bool rtl: Qt.application.layoutDirection === Qt.RightToLeft
        function home() { contentX = rtl ? Math.max(0, contentWidth - width) : 0 }
        function clamp() { contentX = Math.max(0, Math.min(contentWidth - width, contentX)) }
        property real lastContentWidth: 0
        property real lastWidth: 0
        function settle() {
            const wasHome = rtl ? contentX >= lastContentWidth - lastWidth - 0.5 : contentX <= 0.5
            if (!interactive || wasHome) home(); else clamp()
            lastContentWidth = contentWidth
            lastWidth = width
        }
        onWidthChanged: settle()
        onContentWidthChanged: settle()
        WheelHandler {
            enabled: scroller.interactive
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (event) => {
                const d = event.angleDelta.y !== 0 ? event.angleDelta.y : event.angleDelta.x
                scroller.contentX = Math.max(0, Math.min(scroller.contentWidth - scroller.width, scroller.contentX - d))
            }
        }

    Row {
        id: row
        anchors.left: parent.left // (mirrored: the right)
        anchors.leftMargin: dock.leftPad
        y: 0
        spacing: 6

        DockChip {
            id: changesChip
            objectName: "dockChanges"
            owner: dock
            visible: !dock.lean
            readonly property var form: dock.look("changes", dock.level)
            parts: form.parts
            dim: form.dim
            active: dock.openTab === "changes"
            animate: !dock.quiet
            tip: dock.tipFor("changes")
            onClicked: dock.inspect("changes")
        }
        DockChip {
            objectName: "dockPulls"
            owner: dock
            readonly property var form: dock.look("pulls", dock.level, dock.bare)
            parts: form.parts
            dim: form.dim
            active: dock.openTab === "pulls"
            animate: !dock.quiet
            tip: dock.tipFor("pulls")
            onClicked: dock.inspect("pulls")
        }
        Item { // this chat's | the project's (the shared views leave together, when bare)
            visible: !dock.bare
            width: 9
            height: 26
            Rectangle { anchors.centerIn: parent; width: 1; height: 14; color: Ui.line }
        }
        Repeater {
            model: [{ key: "artifacts", name: "dockArtifacts" }, { key: "memory", name: "dockMemory" }, { key: "skills", name: "dockSkills" }]
            DockChip {
                required property var modelData
                objectName: modelData.name
                owner: dock
                visible: !dock.bare // (the shared views leave together, when bare)
                readonly property var form: dock.look(modelData.key, dock.level)
                parts: form.parts
                dim: form.dim
                active: dock.openTab === modelData.key
                animate: !dock.quiet
                tip: dock.tipFor(modelData.key)
                onClicked: dock.inspect(modelData.key)
            }
        }
        ConnectedToolsChip { // its list opens under it
            id: toolsChip
            owner: dock
            visible: !dock.bare
            readonly property var form: dock.look("tools", dock.level)
            parts: form.parts
            dim: form.dim
            animate: !dock.quiet
        }
    }
    }
    Rectangle { // more past the end
        id: more
        objectName: "dockMore"
        readonly property bool rtl: Qt.application.layoutDirection === Qt.RightToLeft
        visible: scroller.interactive && (rtl ? scroller.contentX > 1 : scroller.contentX < scroller.contentWidth - scroller.width - 1)
        anchors.right: parent.right // (mirrored: the left)
        anchors.rightMargin: dock.endRoom
        width: 28
        height: 26
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, more.rtl ? 1 : 0) }
            GradientStop { position: 1; color: Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, more.rtl ? 0 : 1) }
        }
    }
}
