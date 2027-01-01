import QtQuick
import Switchboard

// The comments on a design canvas that wait to be sent together: kept on this computer
// (Backend::setCanvasNotes), so closing the view or the app loses none, and sent as one message.
// CanvasQueueBar shows how many, CanvasQueueList is where they're read, changed and sent.
// A comment keeps the part's name and the version it was written on, whatever shows later.
QtObject {
    id: queue
    property string artifactId: ""
    property string title: ""
    property var to: ({ id: "", title: "", coordinator: false }) // ArtifactPanel.target()
    property var writer: null // CanvasComposer: it writes the message
    property var items: []      // [{uid, id, label, version, text, mentions: [{model_id, text, start}]}]
    property var removed: null  // {item, index}: the last one removed (its Undo)
    property var flights: ({})  // artifact id → the uids on their way
    property var errors: ({})   // artifact id → why its last send failed
    readonly property int most: 50
    readonly property int count: items.length
    readonly property var sendingUids: flights[artifactId] || []
    readonly property bool sending: sendingUids.length > 0
    readonly property string error: errors[artifactId] || ""
    signal sent(string artifactId, var items, string toTitle)
    signal failed(string artifactId, int count, string why, bool kept)
    signal said(string message)
    signal discarded()

    function load(id) {
        artifactId = id
        removed = null
        items = stored(id)
    }
    function stored(id) { return id === "" ? [] : (backend.canvasNotes(id).items || []).slice() }
    function write(id, list) {
        const err = id === "" ? "" : backend.setCanvasNotes(id, { items: list })
        if (id === artifactId)
            items = list
        if (err)
            said(qsTr("Your comments can't be kept on this computer: %1").arg(err))
    }
    function at(uid) { return items.findIndex(c => c.uid === uid) }
    function locked(uid) { return sendingUids.indexOf(uid) >= 0 }
    function onPart(id) { return items.filter(c => c.id === id) }

    // the comment as it's kept: trimmed, its tokens where they are in that
    function trimmed(text, mentions) {
        const lead = Math.max(0, text.search(/\S/))
        return { text: text.trim(), mentions: (mentions || []).map(m => ({ model_id: m.model_id, text: m.text, start: m.start - lead })) }
    }
    // → its uid ("": not added)
    function add(part, text, mentions) {
        if (text.trim() === "")
            return ""
        setError(artifactId, "")
        const uid = Date.now().toString(36) + Math.random().toString(36).slice(2, 10)
        write(artifactId, items.concat([Object.assign({ uid: uid, id: part.id, label: part.label, version: part.version }, trimmed(text, mentions))]))
        return uid
    }
    // (emptied: it goes)
    function save(uid, text, mentions) {
        const i = at(uid)
        if (i < 0 || locked(uid))
            return
        if (text.trim() === "")
            return remove(uid)
        const now = Object.assign({}, items[i], trimmed(text, mentions))
        if (JSON.stringify(now) === JSON.stringify(items[i]))
            return
        setError(artifactId, "")
        const list = items.slice()
        list[i] = now
        write(artifactId, list)
    }
    function remove(uid) {
        const i = at(uid)
        if (i < 0 || locked(uid))
            return
        removed = { item: items[i], index: i }
        setError(artifactId, "")
        write(artifactId, items.filter(c => c.uid !== uid))
    }
    function undo() {
        if (!removed)
            return
        const list = items.slice()
        list.splice(Math.min(removed.index, list.length), 0, removed.item)
        removed = null
        write(artifactId, list)
    }
    function discard() {
        if (sending)
            return
        removed = null
        setError(artifactId, "")
        write(artifactId, [])
        discarded()
    }
    // the artifact is gone, and what was kept for it
    function forget() {
        removed = null
        items = []
    }

    // ---- sending ----
    function unionOf(list) {
        const seen = {}, out = []
        for (const c of list)
            for (const m of (c.mentions || []))
                if (!seen[m.model_id + " " + m.text]) {
                    seen[m.model_id + " " + m.text] = true
                    out.push({ model_id: m.model_id, text: m.text })
                }
        return out
    }
    function gone(m) { return backend.modelsLoaded && !backend.models.some(x => x.id === m.model_id) }
    // why they can't go as they are: {text, uids: the comments it's about}, or null
    readonly property var blocked: {
        if (!items.length)
            return null
        const naming = items.filter(c => (c.mentions || []).length > 0)
        const lost = naming.filter(c => c.mentions.some(m => gone(m)))
        if (lost.length)
            return { text: qsTr("A model named on %1 is gone: edit the comment to replace it.").arg(lost[0].id), uids: lost.map(c => c.uid) }
        const union = unionOf(items)
        const firsts = [] // one comment for each model
        for (const c of naming)
            for (const m of c.mentions)
                if (!firsts.some(f => f.model === m.model_id))
                    firsts.push({ model: m.model_id, says: qsTr("%1 names %2").arg(c.id).arg(m.text.replace(/^@/, "")) })
        if (firsts.length > 1 && !to.coordinator)
            return { text: qsTr("Only one model per send here: %1. Edit one.").arg(firsts.map(f => f.says).join(", ")), uids: naming.map(c => c.uid) }
        if (union.length > 10)
            return { text: qsTr("A message names 10 models at most; these name %1.").arg(union.length), uids: naming.map(c => c.uid) }
        if (!to.id)
            return { text: qsTr("No chat to send to. Open a chat of this project first."), uids: [] }
        return null
    }
    function setError(id, why) {
        if ((errors[id] || "") === why)
            return
        const e = Object.assign({}, errors)
        if (why)
            e[id] = why
        else
            delete e[id]
        errors = e
    }
    function setFlight(id, uids) {
        const f = Object.assign({}, flights)
        if (uids.length)
            f[id] = uids
        else
            delete f[id]
        flights = f
    }
    // All of them, as one message to the canvas's chat, with no push or pull request grant.
    function send() {
        if (sending || !items.length || blocked)
            return
        const of = artifactId, list = items.slice(), uids = list.map(c => c.uid), toTitle = to.title
        const text = writer.composeAll(title, of, list), mentions = unionOf(list)
        // (the same comments to the same chat have the same client id, after a restart too: a retry
        // after an answer that never came isn't posted twice)
        const cid = "cv-" + Qt.md5([of, to.id, text, JSON.stringify(mentions)].concat(uids).join("\n"))
        const body = { text: text, grant: { push: false, pr: false }, client_id: cid }
        if (mentions.length)
            body.mentions = mentions
        removed = null
        setError(of, "")
        setFlight(of, uids)
        backend.request("POST", "/threads/" + to.id + "/messages", body, (err) => {
            queue.setFlight(of, [])
            if (err) {
                queue.setError(of, err)
                queue.failed(of, list.length, err, queue.stored(of).length > 0) // (they go with a deleted artifact)
                return
            }
            queue.write(of, queue.stored(of).filter(c => uids.indexOf(c.uid) < 0)) // (any added meanwhile stay)
            queue.sent(of, list, toTitle)
        })
    }
}
