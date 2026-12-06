pragma Singleton
import QtQuick

// The open chat's changes (GET /threads/{id}/changes), shared by the chat dock's Changes chip
// and the Changes views (side panel and large), so they make one request between them. Each
// chat's last answer is kept while the app runs: a chat opened again shows its numbers at
// once, then reads them again in the background.
// Read when a chat is opened (after a short wait, so cycling through chats with Ctrl+Up/Down
// doesn't read every one), when its turn ends (the branch is published then) and on Refresh.
// The coordinator has no checkout and nothing to read.
//   Changes.repos, Changes.summary, Changes.fetch()
Item {
    id: ch
    readonly property string tid: backend.threadId
    // the coordinator (core leanChat): no changes of its own
    readonly property bool lean: backend.thread.kind === "orchestrator" && !backend.thread.parent_id

    property var cache: ({})    // chat id -> { repos, error }
    property var kept: []       // the chats in it, the last read last
    property var inflight: ({}) // chat id -> when its request left
    property var again: ({})    // chat id -> asked for again while its request was out
    property int rev: 0         // bumped when the maps above change

    // the open chat's, as last read
    property var repos: []
    property string error: ""  // the request failed (the numbers are unknown)
    property bool known: false // an answer came for it (now or before)
    readonly property bool loading: (rev, tid !== "" && inflight[tid] !== undefined)
    signal updated(string tid) // an answer for this chat (or its kept one, when it is opened)
    property bool afterTurn: false // (while updated() runs: the answer read when a turn ended)
    property var turnEnded: ({})   // chat id -> its next answer follows a turn's end

    // What the dock shows: files, lines added and removed (binary files add none), each
    // repository's, and what stops a repository from showing.
    readonly property var summary: {
        const out = { files: 0, added: 0, removed: 0, lines: false, repos: [], issue: "", nothingCommitted: false, base: "" }
        let waiting = 0
        for (const r of repos) {
            const files = r.files || []
            const s = { repo: r.repo, files: files.length, added: 0, removed: 0, lines: false, error: r.error || "" }
            for (const f of files) {
                if (f.added < 0 || f.removed < 0) continue // (binary)
                s.added += f.added; s.removed += f.removed; s.lines = true
            }
            out.files += s.files; out.added += s.added; out.removed += s.removed; out.lines = out.lines || s.lines
            if (s.error === "Nothing committed yet.") waiting++
            else if (s.error && !out.issue) out.issue = r.repo + ": " + s.error
            if (!out.base && r.base) out.base = r.base
            out.repos.push(s)
        }
        out.nothingCommitted = repos.length > 0 && waiting === repos.length
        return out
    }

    function take(t) {
        const e = cache[t]
        repos = e ? e.repos : []
        error = e ? e.error : ""
        known = !!e
    }
    function fetch() {
        const t = tid
        if (t === "" || lean) return
        if (t === waitFor) wait.stop() // (this read is the one it waited for)
        // one request at a time per chat: asked again meanwhile, it goes again once it's back
        // (the branch may have moved since it left). (A request lost for good doesn't block.)
        if (inflight[t] !== undefined && Date.now() - inflight[t] < 30000) { again[t] = true; return }
        inflight[t] = Date.now()
        rev++
        backend.request("GET", "/threads/" + t + "/changes", null, (err, data) => {
            delete inflight[t]
            // (a list, as a plain array; an answer that isn't one: none)
            const list = !err && data && typeof data === "object" && typeof data.length === "number" ? Array.prototype.slice.call(data) : []
            cache[t] = { repos: list, error: err || "" }
            // (the chats read last are kept: their patches can be large)
            kept = kept.filter(x => x !== t).concat([t])
            while (kept.length > 24) { const old = kept.shift(); if (old !== ch.tid) delete cache[old] }
            rev++
            if (t === ch.tid) take(t)
            afterTurn = !!turnEnded[t] && !err
            delete turnEnded[t]
            updated(t)
            afterTurn = false
            if (again[t]) { delete again[t]; if (t === ch.tid) fetch() }
        })
    }
    // read once if nothing is known yet (a view coming into sight)
    function ensure() { if ((!known || error !== "") && !loading) fetch() } // (a failed read is tried again)

    // a chat opened: what it showed before at once, read again after a short wait
    property string waitFor: ""
    Timer { id: wait; interval: 250; onTriggered: if (ch.waitFor === ch.tid) ch.fetch() }
    function opened() {
        waitFor = tid
        if (tid !== "") wait.restart() // (fetch() leaves the coordinator out: its kind may not be known yet)
    }
    onTidChanged: { take(tid); updated(tid); opened() }
    // a turn ended: the status left running or starting in the same chat (the thread itself
    // says which chat it is: the id and the status change together)
    property string lastTid: ""
    property string lastStatus: ""
    Connections {
        target: backend
        function onThreadSelected() { ch.opened() }
        function onThreadChanged() {
            const t = backend.thread.id || "", s = backend.thread.status || ""
            const busy = (x) => x === "running" || x === "starting"
            if (t === ch.lastTid && t === ch.tid && busy(ch.lastStatus) && !busy(s)) { ch.turnEnded[t] = true; ch.fetch() }
            ch.lastTid = t
            ch.lastStatus = s
        }
    }
    Component.onCompleted: { lastTid = backend.thread.id || ""; lastStatus = backend.thread.status || ""; take(tid); opened() }
}
