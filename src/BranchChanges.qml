import QtQuick

// What a chat committed on its branch, per repository (GET /threads/{id}/changes), read when
// asked: each read runs git in a container on the server, so nothing polls it.
//   BranchChanges { id: branch; thread: backend.threadId }  branch.load(); branch.repos
QtObject {
    id: bc
    property string thread: ""
    property var repos: []    // [{repo, branch, base, head, commits, files, truncated, error}]
    property string error: ""
    property bool known: false // an answer came for this chat
    property bool loading: false
    property bool again: false
    property int gen: 0
    onThreadChanged: { gen++; repos = []; error = ""; known = false; loading = false; again = false }
    function repo(name) { return repos.find(r => r.repo === name) || null }
    function load() {
        if (thread === "") return
        if (loading) { again = true; return }
        const g = ++gen
        loading = true
        backend.request("GET", "/threads/" + thread + "/changes", null, (err, data) => {
            if (g !== bc.gen) return
            bc.loading = false
            bc.error = err || ""
            if (!err) {
                const list = data && typeof data.length === "number" ? Array.prototype.slice.call(data) : []
                if (JSON.stringify(list) !== JSON.stringify(bc.repos)) bc.repos = list
            }
            bc.known = true
            if (bc.again) { bc.again = false; bc.load() }
        })
    }
}
