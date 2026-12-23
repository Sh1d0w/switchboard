pragma Singleton
import QtQuick

// A chat's code review: its comments on the diff (drafts too, kept on the server, so
// they survive closing the panel or switching chats) and what the review UI remembers per
// chat while the app runs: each file's open comment box and its text, which threads are
// open, the overall message, the permission chips of each box and where each file's diff was
// scrolled to.
//   Review.comments, Review.drafts, Review.addDraft(...), Review.reveal(...)
Item {
    id: rv
    // the chat whose review this is: a request's shown in the Pull requests view, else the open one
    property string shownFor: ""
    readonly property string tid: shownFor || backend.threadId
    property var pullDrafts: ({})    // "project/repo#number" -> the comment being written on a request
    property var comments: []
    readonly property var drafts: comments.filter(c => c.state === "draft")
    property bool loading: false
    property int gen: 0

    // ---- remembered per chat (swapped when the open chat changes) ----
    // each file's open comment box ("repo|path" -> {repo, path, side, line_start, line_end,
    // commit, snippet, text, fresh}): one per file, so opening one elsewhere loses nothing
    property var composers: ({})
    property var expanded: ({})      // comment id -> open (true) / folded (false), where the user chose
    property var outdatedOpen: ({})  // "repo|path" -> the file's "Outdated comments" section is open
    property var scroll: ({})        // "repo|path" -> {old, new, offset}: the diff's top line
    property string overall: ""      // the review's overall message
    property var notes: ({})         // "reply:<id>" / "edit:<id>" -> text being written in a thread
    // the permission chips of each box ("review", "composer:repo|path", "reply:<id>" ->
    // {push, pr}): what one box allows, another doesn't
    property var grants: ({})
    property int rev: 0              // bumped when the plain maps above change
    property var perChat: ({})
    property string shownTid: ""

    // A file:line chip in the chat asks for the diff at that line: the Pull requests view opens
    // the repository's request there (PullsPanel, then PullDetail or BranchDetail scrolls).
    signal revealRequested(string repo, string path, string side, int line, string commentId)
    property var pendingReveal: null
    function reveal(repo, path, side, line, commentId) {
        pendingReveal = { tid: backend.threadId, repo: repo, path: path, side: side, line: line, comment: commentId || "" }
        if (commentId) setExpanded(commentId, true)
        revealRequested(repo, path, side, line, commentId || "")
    }

    onTidChanged: {
        if (shownTid !== "")
            perChat[shownTid] = { composers: composers, expanded: expanded, outdatedOpen: outdatedOpen, scroll: scroll,
                                  overall: overall, notes: notes, grants: grants }
        const s = perChat[tid] || {}
        composers = s.composers || ({})
        expanded = s.expanded || ({})
        outdatedOpen = s.outdatedOpen || ({})
        scroll = s.scroll || ({})
        overall = s.overall || ""
        notes = s.notes || ({})
        grants = s.grants || ({})
        shownTid = tid
        comments = []
        rev++
        load()
    }

    Connections {
        target: backend
        function onReviewEvent(threadId, type) { if (threadId === rv.tid) rv.load() }
    }

    property bool queued: false
    function load() { if (!queued) { queued = true; Qt.callLater(fetch) } }
    function fetch() {
        queued = false
        if (!tid) return
        const g = ++gen, t = tid
        loading = true
        backend.request("GET", "/threads/" + t + "/review", null, (err, data) => {
            if (g !== gen || t !== tid) return
            loading = false
            if (err) return
            const next = data.comments || []
            if (JSON.stringify(next) !== JSON.stringify(comments)) comments = next
        })
    }

    // ---- what the UI asks ----
    function forFile(repo, path) { return comments.filter(c => c.repo === repo && c.path === path) }
    function isExpanded(c) {
        const e = expanded[c.id]
        return e !== undefined ? e : !(c.state === "resolved" || c.outdated)
    }
    function setExpanded(id, on) { expanded[id] = on; rev++ }
    function setOutdatedOpen(key, on) { outdatedOpen[key] = on; rev++ }
    // text being written in a thread (a reply, a draft's edit): kept while threads are rebuilt
    function note(key) { return notes[key] }
    function setNote(key, text) { notes[key] = text }
    function openNote(key, text) { notes[key] = text; rev++ }
    function closeNote(key) { delete notes[key]; rev++ }
    function mentionsGit(text) { return /\b(push|publish|pull request|merge request)\b/i.test(text) || /\b(PR|MR)s?\b/.test(text) }
    function lineLabel(c) {
        return c.line_end > c.line_start ? qsTr("lines %1–%2").arg(c.line_start).arg(c.line_end) : qsTr("line %1").arg(c.line_start)
    }
    function shortRef(c) { // greet.py:12 / greet.py:10–14
        const name = String(c.path).split("/").pop()
        return name + ":" + c.line_start + (c.line_end > c.line_start ? "–" + c.line_end : "")
    }
    function stateLabel(c) {
        if (c.state === "draft") return qsTr("Draft")
        return ({ open: qsTr("Open"), replied: qsTr("Replied"), resolved: qsTr("Resolved") })[c.state] || c.state
    }
    function stateTint(c) {
        if (c.state === "draft") return Ui.warn
        if (c.outdated && c.state !== "resolved") return Ui.muted
        return ({ open: Ui.accent, replied: Ui.link, resolved: Ui.ok })[c.state] || Ui.muted
    }
    function stateIcon(c) {
        return ({ draft: "pencil", open: "circle-dot", replied: "message-square-reply", resolved: "circle-check" })[c.state] || "circle"
    }
    function ago(ms) {
        const s = Math.max(0, (Date.now() - ms) / 1000)
        if (s < 50) return qsTr("just now")
        if (s < 3600) return qsTr("%1 min ago").arg(Math.max(1, Math.round(s / 60)))
        if (s < 86400) return qsTr("%1 h ago").arg(Math.round(s / 3600))
        return new Date(ms).toLocaleDateString(Qt.locale(), Locale.ShortFormat)
    }

    // ---- permission chips, per box ----
    function grantOf(key) { return grants[key] || { push: false, pr: false } }
    function setGrant(key, push, pr) { grants[key] = { push: push, pr: pr }; rev++ }
    function takeGrant(key) { const g = grantOf(key); delete grants[key]; rev++; return g }

    // ---- the comment boxes (one per file) ----
    function composerFor(repo, path) { return composers[repo + "|" + path] || null }
    function openComposer(repo, path, commit, anchor) {
        if (!anchor || !anchor.side) return
        const key = repo + "|" + path, old = composers[key]
        const next = Object.assign({}, composers)
        next[key] = { repo: repo, path: path, commit: commit, side: anchor.side, line_start: anchor.line_start,
                      line_end: anchor.line_end, snippet: anchor.snippet, text: old ? old.text : "", fresh: true }
        composers = next
    }
    function closeComposer(repo, path) {
        const next = Object.assign({}, composers)
        delete next[repo + "|" + path]
        composers = next
        delete grants["composer:" + repo + "|" + path]
        rev++
    }
    // the code a comment keeps, under the server's 8 KB (whole lines; a few chars per byte)
    function cutSnippet(s) {
        if (s.length <= 2600) return s
        const lines = s.split("\n"), out = []
        let n = 0
        for (const l of lines) {
            if (n + l.length + 1 > 2600) break
            out.push(l); n += l.length + 1
        }
        return out.length ? out.join("\n") : s.slice(0, 2600)
    }
    function composerInput(c, text) {
        return { repo: c.repo, path: c.path, side: c.side, line_start: c.line_start, line_end: c.line_end,
                 commit: c.commit, snippet: cutSnippet(c.snippet || ""), body: text }
    }
    // What the user wrote and hasn't added yet: open boxes with text (any file) and draft
    // edits not saved. Sending asks before leaving them behind.
    function unfinished() {
        const out = []
        for (const k in composers)
            if ((composers[k].text || "").trim() !== "") out.push(composers[k].path.split("/").pop() + ":" + composers[k].line_end)
        for (const k in notes)
            if (k.startsWith("edit:")) {
                const c = comments.find(x => "edit:" + x.id === k)
                if (c && (notes[k] || "").trim() !== (c.body || "").trim()) out.push(shortRef(c))
            }
        return out
    }

    // ---- actions (done(error) once the server answered) ----
    function call(method, path, body, done) {
        const t = tid
        backend.request(method, "/threads/" + t + "/review" + path, body, (err, data) => {
            if (err) backend.toast(err)
            if (t === tid) load()
            if (done) done(err || "", data)
        })
    }
    function addDraft(c, text, done) {
        call("POST", "/comments", composerInput(c, text), (err) => { if (!err) closeComposer(c.repo, c.path); if (done) done(err) })
    }
    function sendNow(c, text, done) {
        const key = "composer:" + c.repo + "|" + c.path
        call("POST", "", { body: "", grant: grantOf(key), drafts: false, comments: [composerInput(c, text)] }, (err) => {
            if (!err) { closeComposer(c.repo, c.path); backend.toast(qsTr("Comment sent to the agent")) }
            if (done) done(err)
        })
    }
    function sendReview(done) {
        const n = drafts.length
        call("POST", "", { body: overall, grant: grantOf("review"), drafts: true, comments: [] }, (err) => {
            if (!err) {
                overall = ""
                takeGrant("review")
                backend.toast(n === 1 ? qsTr("Review sent: 1 comment") : qsTr("Review sent: %1 comments").arg(n))
            }
            if (done) done(err)
        })
    }
    function discard(done) { call("DELETE", "/comments", null, (err) => { if (!err) overall = ""; if (done) done(err) }) }
    function deleteDraft(id, done) { call("DELETE", "/comments/" + id, null, done) }
    function editDraft(id, body, done) { call("PATCH", "/comments/" + id, { body: body }, done) }
    function setState(id, state, done) {
        if (state === "resolved") setExpanded(id, false)
        else setExpanded(id, true)
        call("PATCH", "/comments/" + id, { state: state }, done)
    }
    function reply(id, body, done) {
        call("POST", "/comments/" + id + "/replies", { body: body, grant: grantOf("reply:" + id) }, (err) => {
            if (!err) takeGrant("reply:" + id)
            if (done) done(err)
        })
    }
}
