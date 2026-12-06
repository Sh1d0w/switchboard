pragma Singleton
import QtQuick

// The open chat's changes (GET /threads/{id}/changes), shared by the chat dock's Changes chip
// and the Changes views (side panel and large), so they make one request between them. Each
// chat's last answer is kept while the app runs (the 24 read last): a chat opened again shows
// its numbers at once, then reads them again in the background.
// Read when a chat is opened (after a short wait, so cycling through chats with Ctrl+Up/Down
// doesn't read every one; an archived chat only when its Changes show), when its turn ends
// (the branch is published then), on Refresh, when a view shows an answer older than 15 s
// (or a failed or missing one), and after a reconnect when the open chat's read failed.
// The coordinator has no checkout and nothing to read.
//   Changes.repos, Changes.summary, Changes.fetch(), Changes.ensure(maxAge)
Item {
    id: ch
    readonly property string tid: backend.threadId
    // the coordinator (core leanChat): no changes of its own
    readonly property bool lean: backend.thread.kind === "orchestrator" && !backend.thread.parent_id

    property var cache: ({})    // chat id -> { repos, error, at }: at, when repos were read (0: never)
    property var kept: []       // the chats in it, the last read last
    property var inflight: ({}) // chat id -> { at, gen }: the request on its way
    property var latest: ({})   // chat id -> the generation of its latest request (older answers are dropped)
    property var again: ({})    // chat id -> asked for again while its request was out
    property var turnEnded: ({}) // chat id -> the step at which its turn ended
    property int step: 0        // counts turn ends and requests, to order them
    property int rev: 0         // bumped when the maps above change
    readonly property int timeout: 65000 // (a request out longer than the server's 60 s is given up)

    // the open chat's, as last read
    property var repos: []
    property string error: ""  // the last read failed (repos: the answer before it, if any)
    property bool known: false // an answer came for it (now or before)
    property double readAt: 0  // when repos were read (0: never)
    readonly property bool stale: error !== "" && readAt > 0 // failed, with older numbers to show
    property int viewers: 0    // Changes views showing (an archived chat is read only then)
    readonly property bool loading: (rev, tid !== "" && inflight[tid] !== undefined && Date.now() - inflight[tid].at < timeout)
    signal updated(string tid) // an answer for this chat (or its kept one, when it is opened)
    property bool afterTurn: false // (while updated() runs: the answer was read after a turn ended)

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
        readAt = e ? e.at : 0
        known = !!e
    }
    function fetch() {
        const t = tid
        if (t === "" || lean) return
        if (t === waitFor) wait.stop() // (this read is the one it waited for)
        // one request at a time per chat: asked again meanwhile, it goes again once it's back
        // (the branch may have moved since it left). One out longer than the server's timeout
        // is given up: a new one goes, and only the latest request's answer is taken.
        const out = inflight[t]
        if (out !== undefined && Date.now() - out.at < timeout) { again[t] = true; return }
        const gen = (latest[t] || 0) + 1, mine = ++step
        latest[t] = gen
        inflight[t] = { at: Date.now(), gen: gen }
        rev++
        backend.request("GET", "/threads/" + t + "/changes", null, (err, data) => {
            if (latest[t] !== gen) return // (given up on: a newer request's answer counts)
            delete inflight[t]
            const prev = cache[t]
            if (err) {
                // the numbers read before stay (marked as not read again); only the error changes
                cache[t] = { repos: prev ? prev.repos : [], error: err, at: prev ? prev.at : 0 }
            } else {
                // (a list, as a plain array; an answer that isn't one: none)
                const list = data && typeof data === "object" && typeof data.length === "number" ? Array.prototype.slice.call(data) : []
                cache[t] = { repos: list, error: "", at: Date.now() }
            }
            // (the chats read last are kept: their patches can be large)
            kept = kept.filter(x => x !== t).concat([t])
            while (kept.length > 24) { const old = kept.shift(); if (old !== ch.tid) delete cache[old] }
            rev++
            if (t === ch.tid) take(t)
            // the answer to a read that left after the turn ended (not one already on its way)
            const ended = turnEnded[t]
            afterTurn = ended !== undefined && mine > ended && !err
            if (ended !== undefined && mine > ended) delete turnEnded[t]
            updated(t)
            afterTurn = false
            if (again[t]) { delete again[t]; if (t === ch.tid) fetch() }
        })
    }
    // a view coming into sight: read when nothing is known, the last read failed, or the
    // answer is older than maxAge ms (a base that moved, a request merged meanwhile)
    function ensure(maxAge) {
        const out = inflight[tid] // (not loading: that binding doesn't follow the clock)
        if (out !== undefined && Date.now() - out.at < timeout) return
        if (!known || error !== "" || (maxAge !== undefined && Date.now() - readAt > maxAge)) fetch()
    }

    // a chat opened: what it showed before at once, read again after a short wait (an
    // archived chat isn't: only when its Changes show)
    property string waitFor: ""
    Timer { id: wait; interval: 250; onTriggered: if (ch.waitFor === ch.tid && (!ch.archived(ch.tid) || ch.viewers > 0)) ch.fetch() }
    // archived, or under an archived chat (as the sidebar files it)
    function archived(t) {
        for (let cur = t, depth = 0; cur && depth < 64; ++depth) { // (a cycle can't hang it)
            const row = backend.threadRow(cur)
            if (row.archived) return true
            cur = row.parent_id || ""
        }
        return false
    }
    function opened() {
        waitFor = tid
        if (tid !== "") wait.restart() // (fetch() leaves the coordinator out: its kind may not be known yet)
    }
    // (a turn that ended in the chat left behind no longer lights the pill up when it's back)
    onTidChanged: { turnEnded = ({}); take(tid); updated(tid); opened() }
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
            if (t === ch.lastTid && t === ch.tid && busy(ch.lastStatus) && !busy(s)) { ch.turnEnded[t] = ++ch.step; ch.fetch() }
            ch.lastTid = t
            ch.lastStatus = s
        }
        // back online: the open chat's read failed or never came, so read it again
        function onConnectedChanged() {
            if (backend.connected && ch.tid !== "" && (!ch.archived(ch.tid) || ch.viewers > 0) && (!ch.known || ch.error !== "")) ch.fetch()
        }
    }
    Component.onCompleted: { lastTid = backend.thread.id || ""; lastStatus = backend.thread.status || ""; take(tid); opened() }
}
