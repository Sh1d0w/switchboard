import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia
import Switchboard

// A video the agent made (an artifact of kind video), large over the window: watch it, point at
// what should change and send the list to the chat that made it (switchboard-core:
// docs/site/reference/client-contract.md, "Video artifacts" and "Review notes"). Main.qml opens
// it for any click that opens a video (the transcript's card, the Artifacts list, an artifact:
// link); it keeps its own copy of the version shown, so the app's open artifact is free again.
//
// Left: the stage (VideoStage.qml) under a row of marking tools (Point, Area: marks show where,
// the note says what to do; Mark a range for time), over the transport. Right: the
// queued notes ("Changes"), each a card (VideoNoteCard.qml), and the field that adds one; the
// Send button under it. Notes are kept on this computer per artifact and version as they change
// (Backend::setVideoNotes), so closing the viewer or the app loses nothing; a version made from
// notes shows the agent's line for each at the top of the list. Notes go on the newest version
// only; an older one plays its preview (only the newest keeps its full-quality file).
Popup {
    id: vv
    objectName: "videoViewer"
    parent: Overlay.overlay
    anchors.centerIn: parent
    readonly property real winW: parent ? parent.width : 1200
    readonly property real winH: parent ? parent.height : 800
    width: fullscreen || fullWindow ? winW : Math.min(Ui.modalWidth("viewer"), winW - 2 * Ui.modalMargin)
    height: fullscreen || fullWindow ? winH : winH - 2 * Ui.modalMargin
    modal: true
    focus: true
    padding: 0
    closePolicy: Popup.CloseOnPressOutside // (Esc goes through pressEscape(): a mark, a range, fullscreen first)
    Overlay.modal: ModalBackdrop { color: Qt.rgba(0, 0, 0, vv.fullscreen ? 1 : 0.5) }
    background: Rectangle { color: vv.fullscreen ? "black" : Ui.raised; radius: vv.fullscreen || vv.fullWindow ? 0 : Ui.modalRadius; border.color: vv.fullscreen ? "transparent" : Ui.line }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.modalIn }
        NumberAnimation { property: "scale"; from: 0.98; to: 1; duration: Ui.modalIn; easing.type: Easing.OutCubic }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.modalOut } }

    // ---- the version shown ----
    property var art: ({})          // GET /artifacts/{id}[?version=N]: {id, version, title, content, thread_id, project_id…}
    property var man: null          // its manifest
    property int latest: 0
    readonly property string aid: art.id || ""
    readonly property int ver: art.version || 0
    readonly property bool newest: ver >= latest
    readonly property real fps: man && man.fps > 0 ? man.fps : 30
    readonly property real duration: man ? man.duration : 0
    readonly property real aspect: man && man.width > 0 && man.height > 0 ? man.width / man.height : 16 / 9
    property int newVersion: 0      // a newer one came while this one shows ("Version N is ready")
    property string opening: ""     // a click asked for this one: it opens when it comes
    // a full-quality file is kept for the newest version only (switchboard-core: the video's
    // retention): an older one offers its preview
    readonly property bool fileKept: !!(man && man.file && man.file.sha && !man.file_removed)

    // ---- the preview, downloaded into the cache (it plays from there) ----
    property string previewUrl: ""
    property string loadError: ""
    property bool decodeError: false
    property real received: 0
    property real total: 0
    property double loadStart: 0
    property int fetchHandle: 0

    // ---- notes ----
    property var store: ({})        // Backend::videoNotes: {drafts: {"N": [...]}, sent: {"N": [...]}}
    property var drafts: []         // this version's, in order
    readonly property var sentGroups: (store.sent || {})[String(ver)] || []
    property var removed: null      // the note just removed, while its Undo is offered: {note, index}
    property var draft: null        // the mark being placed: {mark, area, point}
    property string tool: "area"    // the marking tool: "area" (a drag marks an area, a click a point) or "point"
    property bool rangeMode: false
    property real rangeFrom: -1
    property real rangeTo: -1
    readonly property bool hasRange: rangeFrom >= 0 && rangeTo > rangeFrom
    property string editingUid: ""
    property bool sending: false
    property string sendError: ""
    property string sentTo: ""      // after a send: the chat's title (the status line)
    property string sentToId: ""
    property int sentVer: 0         // the version they were sent on (the line is that version's)
    property var clientIds: ({})    // a review's text → its client id (a retry isn't posted twice)
    property string deleting: ""    // the artifact the header's "Delete for good" is deleting
    property bool fullscreen: false
    property bool fullWindow: false // the header's toggle: the viewer fills the window
    property int wasVisibility: Window.Windowed
    // where the notes go: the chat that made the video, else the one open (ArtifactPanel.target)
    readonly property var to: (backend.rawThreads, target())

    function target() {
        const mk = (t, title) => ({ id: t.id, title: t.title || title, coordinator: t.kind === "orchestrator" && !t.parent_id, model: t.model_id || "" })
        const own = art.thread_id ? backend.threadRow(art.thread_id) : ({})
        if (own.id && !own.archived)
            return mk(own, qsTr("its chat"))
        const pid = art.project_id || backend.projectId
        const open = backend.threadId ? backend.threadRow(backend.threadId) : ({})
        return open.id && (!pid || !open.project_id || open.project_id === pid) ? mk(open, qsTr("this chat")) : { id: "", title: "", coordinator: false, model: "" }
    }

    // ---- opening, versions, closing ----
    function show(a) {
        const same = a.id === aid
        if (!same) {
            fullscreen = false
            fullWindow = false
            sentTo = ""
            sentToId = ""
            newVersion = 0
            removed = null
            clientIds = ({})
        }
        latest = Math.max(a.latest || 0, a.version || 0, same ? latest : 0)
        take(a, -1)
        opening = ""
        if (!opened)
            open()
        if (latest <= ver) { // (an artifact not in the project's list: is this the newest?)
            const id = a.id
            backend.request("GET", "/artifacts/" + id, null, (err, n) => {
                if (!err && n && n.id === vv.aid && (n.version || 0) > vv.latest)
                    vv.latest = n.version
            })
        }
    }
    // a version's data in: its manifest, its notes, its preview (at: the moment to show, -1 the start)
    function take(a, at) {
        stopFetch()
        removed = null // (an Undo is for the version it was offered on)
        undoTimer.stop()
        art = a
        man = Ui.videoManifest(a.content)
        if (man)
            Ui.videoManifests[a.id + "@" + a.version] = man
        store = keptNotes(a.id)
        drafts = ((store.drafts || {})[String(a.version)] || []).map(asMark)
        draft = null
        editingUid = ""
        rangeFrom = rangeTo = -1
        rangeMode = false
        sendError = ""
        stage.startAt = at // (a version switch keeps the moment shown)
        field.text = ((store.typing || {})[String(a.version)]) || "" // (what was being typed, kept)
        field.cursorPosition = field.length // (typing goes on after it)
        loadPreview()
    }
    function goTo(version) {
        if (version < 1 || version > latest || version === ver)
            return
        keepTyping()
        const at = stage.time
        const id = aid, from = ver
        backend.request("GET", "/artifacts/" + id + "?version=" + version, null, (err, a) => {
            if (id !== vv.aid)
                return
            if (err) { toast.show(qsTr("Couldn't open v%1: %2").arg(version).arg(err)); return }
            // a note being typed when a newer version came (notes go on the newest only) comes
            // along to it, unless one is being typed there already
            const typed = from === vv.ver && !vv.newest ? field.text : ""
            vv.take(a, at)
            if (typed.trim() !== "" && vv.newest && field.text === "") {
                field.text = typed
                field.cursorPosition = field.length
                const s = Object.assign({}, vv.store)
                const typing = Object.assign({}, s.typing || {})
                delete typing[String(from)]
                s.typing = typing
                vv.store = s
                vv.keepTyping()
            }
            if (version >= vv.newVersion)
                vv.newVersion = 0
        })
    }
    function goNewest() { goTo(latest) }
    onAboutToHide: keepTyping()
    // a note being typed stays with the version, as the queue does (closing loses nothing)
    function keepTyping() {
        if (aid === "")
            return
        const t = field.text.trim() !== "" ? field.text : ""
        const was = ((store.typing || {})[String(ver)]) || ""
        if (t === was)
            return
        const s = Object.assign({}, store)
        const typing = Object.assign({}, s.typing || {})
        if (t) typing[String(ver)] = t
        else delete typing[String(ver)]
        s.typing = typing
        store = s
        backend.setVideoNotes(aid, s)
    }
    onClosed: {
        stopFetch()
        previewUrl = "" // (the file goes first: a stop on it would load it again)
        stage.player.stop()
        if (fullscreen)
            leaveFullscreen()
        art = ({})
        man = null
        if (removed)
            dropRemoved()
    }

    function loadPreview() {
        previewUrl = ""
        loadError = ""
        decodeError = false
        received = 0
        total = man && man.review ? man.review.size || 0 : 0
        if (!man) {
            loadError = qsTr("This isn't a video this app can play.")
            return
        }
        loadStart = Date.now()
        const id = aid, v = ver
        fetchHandle = backend.fetchBlobProgress(man.review.sha, (art.title || "video") + "-v" + v + "-preview.mp4",
            (got, all) => {
                if (id !== vv.aid || v !== vv.ver) return
                vv.received = got
                if (all > 0) vv.total = all
            },
            (url, err) => {
                if (id !== vv.aid || v !== vv.ver) return
                vv.fetchHandle = 0
                if (err) { vv.loadError = err; return }
                vv.previewUrl = url
            })
    }
    function stopFetch() {
        if (fetchHandle)
            backend.cancelBlobFetch(fetchHandle)
        fetchHandle = 0
    }
    readonly property bool loading: !!man && previewUrl === "" && loadError === ""
    readonly property string loadLine: {
        const parts = [qsTr("Loading the preview")]
        if (total > 0)
            parts.push(qsTr("%1 of %2").arg(Ui.fileSize(received).replace(/ .*$/, "")).arg(Ui.fileSize(total)))
        const secs = (Date.now() - loadStart) / 1000
        if (duration > 20 * 60 && secs > 5 && received > 0 && total > received) // (a long one: how long still)
            parts.push(Ui.timeLeft((total - received) / (received / secs)))
        return parts.join(" · ")
    }

    // ---- the app's own word on this artifact: a new version, deleted, the chat's question ----
    Connections {
        target: backend
        function onEventReceived(ev) {
            if (!vv.opened || vv.aid === "")
                return
            const p = ev.payload || {}
            if (ev.type === "artifact" && p.id === vv.aid && p.action !== "deleted") {
                const v = p.version || 0
                if (v > vv.latest) {
                    vv.latest = v
                    vv.newVersion = v // (nothing switches under the user's hands)
                }
            }
        }
        function onArtifactOpenFailed(id) {
            if (id === vv.opening)
                vv.opening = ""
        }
    }
    // a question from the agent the notes go to
    readonly property bool asked: (backend.inbox, to.id !== "" && backend.inbox.some(i => i.kind === "question" && i.thread_id === to.id))

    // ---- notes ----
    function uid() { return "n" + Date.now().toString(36) + Math.random().toString(36).slice(2, 8) }
    function r3(v) { return Math.round(v * 1000) / 1000 }
    // a time on the frame grid, in seconds to the millisecond
    function onGrid(t) { return r3(Math.round(t * fps) / fps) }
    function save() {
        const s = Object.assign({}, store)
        const d = Object.assign({}, s.drafts || {})
        if (drafts.length)
            d[String(ver)] = drafts
        else
            delete d[String(ver)]
        s.drafts = d
        const typing = Object.assign({}, s.typing || {})
        if (field.text.trim() !== "")
            typing[String(ver)] = field.text
        else
            delete typing[String(ver)]
        s.typing = typing
        if (removed)
            s.removed = removed.note
        else
            delete s.removed
        store = s
        const err = backend.setVideoNotes(aid, s)
        if (err)
            toast.show(qsTr("Couldn't keep the notes on this computer: %1").arg(err))
    }
    // the notes whose moment the playhead is at (within 0.3 s, or inside a range)
    function isCurrent(n) {
        const t = stage.time
        return n.to !== null && n.to !== undefined && n.to > n.at ? t >= n.at - 0.05 && t <= n.to : Math.abs(t - n.at) <= 0.3
    }
    // (the list is made again only when what shows changes, not on every tick of a playing
    // video: the stage would rebuild every mark each frame)
    property var shownShapes: []
    function shownList() {
        const out = []
        if (!previewUrl)
            return out
        for (let i = 0; i < drafts.length; i++)
            if (drafts[i].mark && drafts[i].uid !== editingUid && isCurrent(drafts[i]))
                out.push(Object.assign({ n: i + 1 }, drafts[i]))
        return out
    }
    readonly property string shownKey: (stage.time, drafts, editingUid, previewUrl,
                                        JSON.stringify(shownList().map(s => [s.n, s.uid, s.mark, s.area, s.point])))
    onShownKeyChanged: shownShapes = shownList()
    readonly property string position: {
        if (hasRange)
            return Ui.videoClock(rangeFrom) + "–" + Ui.videoClock(rangeTo)
        const at = qsTr("at %1").arg(Ui.videoClock(stage.frame / fps))
        return draft ? at + " · " + markName(draft.mark) : at
    }
    function markName(m) { return ({ point: qsTr("point"), area: qsTr("area") })[m] || "" }
    // a note kept before marks names a shape: a box or a circle is the area it covered, an arrow
    // the point it pointed at (its tip)
    function asMark(n) {
        if (!n || n.mark !== undefined)
            return n
        const m = Object.assign({}, n)
        const area = (n.shape === "box" || n.shape === "circle") && n.box ? n.box : null
        const point = n.shape === "arrow" ? n.tip || null : n.shape === "point" ? n.point || null : null
        m.mark = area ? "area" : point ? "point" : null
        m.area = area
        m.point = point
        delete m.shape
        delete m.box
        delete m.tail
        delete m.tip
        return m
    }
    // what this computer keeps for a video (Backend::videoNotes), the notes it sent before marks
    // read as marks too (the queued ones: take)
    function keptNotes(id) {
        const s = backend.videoNotes(id)
        if (!s.sent)
            return s
        const sent = {}
        for (const v of Object.keys(s.sent))
            sent[v] = (s.sent[v] || []).map(g => Object.assign({}, g, { notes: (g.notes || []).map(asMark) }))
        return Object.assign({}, s, { sent: sent })
    }
    function addNote() {
        const text = field.text.trim()
        if (text === "" || !newest || !previewUrl)
            return false
        if (editingUid !== "")
            return false
        if (drafts.length >= 50) {
            toast.show(qsTr("A review takes 50 notes at most: send these first."))
            return false
        }
        if (text.length > 2000) {
            toast.show(qsTr("A note takes 2000 characters at most."))
            return false
        }
        if (stage.playing)
            stage.player.pause()
        const id = uid()
        const n = { uid: id, at: hasRange ? onGrid(rangeFrom) : r3(stage.frame / fps), to: hasRange ? onGrid(rangeTo) : null,
                    mark: null, area: null, point: null, text: text, thumb: "",
                    mentions: tokens.payload(text) }
        if (draft) {
            n.mark = draft.mark
            n.area = draft.area || null
            n.point = draft.point || null
            n.thumb = backend.grabVideoThumb(stage.sink, aid, id, 192, 108)
        }
        drafts = drafts.concat([n])
        field.text = ""
        tokens.clear()
        draft = null
        rangeFrom = rangeTo = -1
        rangeMode = false
        save()
        Qt.callLater(() => list.positionViewAtEnd())
        return true
    }
    function noteAt(uid) { return drafts.findIndex(n => n.uid === uid) }
    function seekNote(i, flashIt) {
        const n = drafts[i]
        if (!n)
            return
        if (stage.playing)
            stage.player.pause()
        stage.seekTime(n.at)
        if (n.to !== null && n.to !== undefined && n.to > n.at) {
            rangeFrom = n.at
            rangeTo = n.to
        }
        if (flashIt) {
            list.positionViewAtIndex(i, ListView.Contain)
            const item = list.itemAtIndex(i)
            if (item)
                item.flash = true
        }
    }
    function startEdit(i) {
        const n = drafts[i]
        if (!n || !newest)
            return
        editingUid = n.uid
        seekNote(i, false)
        draft = n.mark ? { mark: n.mark, area: n.area, point: n.point } : null
    }
    function saveEdit(text) {
        const i = noteAt(editingUid)
        if (i < 0)
            return cancelEdit()
        // (the @models whose names the edit took out go with them)
        const n = Object.assign({}, drafts[i], { text: text, mentions: (drafts[i].mentions || []).filter(m => text.indexOf(m.text) >= 0) })
        // the mark as it is now: moved, or another kind (a click with Area is a point), or the
        // first one of a note that had none
        if (draft && JSON.stringify([draft.mark, draft.area || null, draft.point || null]) !== JSON.stringify([n.mark || null, n.area || null, n.point || null])) {
            n.mark = draft.mark
            n.area = draft.area || null
            n.point = draft.point || null
            n.thumb = backend.grabVideoThumb(stage.sink, aid, uid(), 192, 108) || n.thumb
        }
        const d = drafts.slice()
        d[i] = n
        drafts = d
        editingUid = ""
        draft = null
        save()
    }
    function cancelEdit() {
        editingUid = ""
        draft = null
    }
    function removeNote(i) {
        if (removed)
            dropRemoved(true)
        const d = drafts.slice()
        const gone = d.splice(i, 1)[0]
        if (!gone)
            return
        if (gone.uid === editingUid)
            cancelEdit()
        removed = { note: gone, index: i }
        drafts = d
        save()
        toast.show(qsTr("Note removed"), qsTr("Undo"), () => vv.undoRemove())
        undoTimer.restart()
    }
    function undoRemove() {
        if (!removed)
            return
        const d = drafts.slice()
        d.splice(Math.min(removed.index, d.length), 0, removed.note)
        removed = null
        undoTimer.stop()
        drafts = d
        save()
    }
    // the Undo is over: the removed note's thumbnail goes with the next save (now, unless one follows)
    function dropRemoved(quiet) {
        removed = null
        undoTimer.stop()
        if (!quiet && aid !== "")
            save()
    }
    Timer { id: undoTimer; interval: 5000; onTriggered: vv.dropRemoved(false) }
    function moveNote(from, to) {
        if (from < 0 || from >= drafts.length || to < 0 || to >= drafts.length || from === to)
            return
        const d = drafts.slice()
        const n = d.splice(from, 1)[0]
        d.splice(to, 0, n)
        drafts = d
        save()
    }

    // ---- sending ----
    readonly property int pendingCount: drafts.length + (field.text.trim() !== "" && newest ? 1 : 0)
    function meta() {
        return { artifact: aid, version: ver, title: art.title || "", duration: duration, width: man ? man.width || 0 : 0,
                 height: man ? man.height || 0 : 0, fps: fps }
    }
    function mentionsOf(notes) {
        const seen = {}
        const out = []
        for (const n of notes)
            for (const m of (n.mentions || []))
                if (!seen[m.model_id + " " + m.text] && out.length < 10) {
                    seen[m.model_id + " " + m.text] = true
                    out.push({ model_id: m.model_id, text: m.text })
                }
        return out
    }
    function send() {
        if (sending || !to.id || !man)
            return
        if (field.text.trim() !== "" && newest && !addNote())
            return
        if (!drafts.length)
            return
        const notes = drafts.slice(), id = aid, v = ver, dest = to
        const text = backend.videoNotesText(meta(), notes)
        const key = id + "@" + v + " " + dest.id + " " + text
        const cid = clientIds[key] || ("vr-" + Date.now().toString(36) + Math.random().toString(36).slice(2, 10))
        clientIds[key] = cid
        sending = true
        sendError = ""
        backend.sendVideoNotes(dest.id, meta(), notes, mentionsOf(notes), cid, (err) => {
            vv.sending = false
            const here = id === vv.aid && v === vv.ver
            if (err) {
                if (here)
                    vv.sendError = err
                else // (the viewer shows something else by now: said where it is seen)
                    backend.toast(qsTr("Couldn't send the changes. They are kept."))
                return
            }
            delete vv.clientIds[key]
            const group = { at: Date.now(), to: dest.id, notes: notes.map(n => Object.assign({}, n, { mentions: undefined })) }
            const went = {}
            for (const n of notes) went[n.uid] = true
            if (!here) {
                // sent while the viewer went on to another version or video, or closed: the
                // notes are sent all the same, so they leave that version's queue on disk (or a
                // second Send would post them twice)
                const s = Object.assign({}, keptNotes(id))
                const d = Object.assign({}, s.drafts || {})
                const left = (d[String(v)] || []).filter(n => !went[n.uid])
                if (left.length) d[String(v)] = left
                else delete d[String(v)]
                s.drafts = d
                const sent = Object.assign({}, s.sent || {})
                sent[String(v)] = (sent[String(v)] || []).concat([group])
                s.sent = sent
                backend.setVideoNotes(id, s)
                if (id === vv.aid)
                    vv.store = s
                return
            }
            const s = Object.assign({}, vv.store)
            const sent = Object.assign({}, s.sent || {})
            sent[String(v)] = (sent[String(v)] || []).concat([group])
            s.sent = sent
            vv.store = s
            vv.drafts = vv.drafts.filter(n => !went[n.uid]) // (any added meanwhile stay)
            vv.sentTo = dest.title
            vv.sentToId = dest.id
            vv.sentVer = v
            vv.save()
        })
    }

    // ---- fullscreen ----
    function enterFullscreen() {
        const w = vv.parent ? vv.parent.Window.window : null
        if (w) {
            wasVisibility = w.visibility
            w.visibility = Window.FullScreen
        }
        fullscreen = true
        barTimer.restart()
        keysHere() // (the keys are the viewer's: Esc, space, the arrows)
    }
    function leaveFullscreen() {
        const w = vv.parent ? vv.parent.Window.window : null
        if (w && w.visibility === Window.FullScreen)
            w.visibility = wasVisibility === Window.FullScreen ? Window.Windowed : wasVisibility
        fullscreen = false
        keysHere()
    }
    Connections { // fullscreen left by the compositor's own key: the viewer follows
        target: vv.parent ? vv.parent.Window.window : null
        function onVisibilityChanged() {
            if (vv.fullscreen && target.visibility !== Window.FullScreen) {
                vv.fullscreen = false
                vv.keysHere()
            }
        }
    }
    property bool barShown: true
    Timer { id: barTimer; interval: 2500; onTriggered: vv.barShown = false }

    // ---- keys (not while a text field has the keyboard, but for Esc and Ctrl+Enter) ----
    function typing() {
        const f = vv.contentItem ? vv.contentItem.Window.activeFocusItem : null
        return !!f && f.cursorPosition !== undefined && f.selectByMouse !== undefined
    }
    readonly property var speeds: [0.25, 0.5, 1, 1.5, 2]
    function setSpeed(r) {
        stage.player.playbackRate = r // (kept while the app runs; a new start is at 1×)
    }
    function stepSpeed(by) {
        const i = speeds.indexOf(stage.player.playbackRate)
        setSpeed(speeds[Math.max(0, Math.min(speeds.length - 1, (i < 0 ? 2 : i) + by))])
    }
    function seekBy(s) {
        const from = stage.playing ? stage.time : stage.aimFrame() / fps
        stage.seekTime(Math.max(0, Math.min(duration, from + s)))
    }
    function nextNote(dir) {
        if (!drafts.length)
            return
        const t = stage.time
        const order = drafts.map((n, i) => ({ i: i, at: n.at })).sort((a, b) => a.at - b.at)
        const hit = dir > 0 ? order.find(o => o.at > t + 0.05) : order.slice().reverse().find(o => o.at < t - 0.05)
        if (hit)
            seekNote(hit.i, true)
    }
    function markIn() {
        rangeFrom = onGrid(stage.time)
        if (rangeTo <= rangeFrom)
            rangeTo = Math.min(duration, onGrid(rangeFrom + 5))
    }
    function markOut() {
        const t = onGrid(stage.time)
        if (rangeFrom < 0 || t <= rangeFrom)
            rangeFrom = Math.max(0, onGrid(t - 5))
        rangeTo = t
    }
    function clearRange() {
        rangeFrom = rangeTo = -1
        rangeMode = false
    }
    function pressEscape() {
        if (editingUid !== "") { cancelEdit(); return }
        if (draft) { draft = null; return }
        if (hasRange || rangeMode) { clearRange(); return }
        if (typing()) { keysHere(); return } // (out of the note, which stays: the keys work again)
        if (fullscreen) { leaveFullscreen(); return }
        close()
    }
    // a click on a control takes the keyboard from the note (its text stays), so the keys work
    function blurField() {
        if (typing())
            keysHere()
    }
    // the keyboard to the viewer itself; the note loses its focus too, or the scope would hand
    // the keys back to it (a window activated again gives a scope's focused child the keys)
    function keysHere() {
        field.focus = false
        scope.forceActiveFocus()
    }
    function pressKey(e) {
        const ctrl = e.modifiers & Qt.ControlModifier, alt = e.modifiers & Qt.AltModifier, shift = e.modifiers & Qt.ShiftModifier
        if (e.key === Qt.Key_Escape) { pressEscape(); return true }
        if (ctrl && (e.key === Qt.Key_Return || e.key === Qt.Key_Enter)) { send(); return true }
        if (typing() || ctrl)
            return false
        if (alt && e.key === Qt.Key_Left) { goTo(ver - 1); return true }
        if (alt && e.key === Qt.Key_Right) { goTo(ver + 1); return true }
        if (alt || !previewUrl && e.key !== Qt.Key_N)
            return false
        switch (e.key) {
        case Qt.Key_Space: case Qt.Key_K: stage.toggle(); return true
        case Qt.Key_Left: seekBy(shift ? -1 : -5); return true
        case Qt.Key_Right: seekBy(shift ? 1 : 5); return true
        case Qt.Key_Comma: stage.step(-1); return true
        case Qt.Key_Period: stage.step(1); return true
        case Qt.Key_J: stepSpeed(-1); return true
        case Qt.Key_L: stepSpeed(1); return true
        case Qt.Key_Home: stage.seekFrame(0); return true
        case Qt.Key_End: stage.seekFrame(stage.frames - 1); return true
        case Qt.Key_BracketLeft: nextNote(-1); return true
        case Qt.Key_BracketRight: nextNote(1); return true
        case Qt.Key_I: markIn(); return true
        case Qt.Key_O: markOut(); return true
        case Qt.Key_X: clearRange(); return true
        case Qt.Key_P: tool = "point"; return true
        case Qt.Key_A: tool = "area"; return true
        case Qt.Key_M: audio.muted = !audio.muted; return true
        case Qt.Key_F: fullscreen ? leaveFullscreen() : enterFullscreen(); return true
        case Qt.Key_N:
            if (fullscreen) leaveFullscreen()
            field.forceActiveFocus()
            return true
        }
        return false
    }
    readonly property var audio: stage.audio
    Component.onCompleted: {
        audio.volume = Number(backend.pref("video/volume", 1))
        audio.muted = String(backend.pref("video/muted", false)) === "true"
    }
    Connections {
        target: vv.audio
        function onVolumeChanged() { backend.setPref("video/volume", vv.audio.volume) }
        function onMutedChanged() { backend.setPref("video/muted", vv.audio.muted) }
    }
    // looping inside a marked range while it plays
    Connections {
        target: stage.player
        function onPositionChanged() {
            if (vv.hasRange && stage.playing && stage.player.position >= vv.rangeTo * 1000)
                stage.seekMs(vv.rangeFrom * 1000)
        }
    }

    contentItem: FocusScope {
        id: scope
        focus: true
        Keys.onPressed: (e) => { if (vv.pressKey(e)) e.accepted = true }

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // ---- header ----
            Rectangle {
                visible: !vv.fullscreen
                Layout.fillWidth: true
                implicitHeight: 52
                color: "transparent"
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 8
                    spacing: 6
                    Rectangle {
                        implicitWidth: 28; implicitHeight: 28
                        radius: Ui.smallRadius
                        color: Ui.accentSoft
                        Icon { anchors.centerIn: parent; name: "film"; size: 15; color: Ui.accent }
                    }
                    Column {
                        Layout.fillWidth: true
                        Layout.leftMargin: 4
                        Text { textFormat: Text.PlainText; width: parent.width; text: vv.art.title || ""; color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold; elide: Text.ElideRight }
                        Text {
                            objectName: "videoHeaderLine"
                            width: parent.width
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                            text: !vv.man ? qsTr("Video") : [qsTr("Video"), Ui.clock(vv.duration * 1000), Math.min(vv.man.width, vv.man.height) + "p"]
                                      .concat(vv.fileKept && vv.man.file.size > 0 ? [Ui.fileSize(vv.man.file.size)] : [qsTr("preview only")]).join(" · ")
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall
                        }
                    }
                    Row { // the versions (hidden with one)
                        visible: vv.latest > 1 && !deleteArmed.on
                        spacing: 2
                        IconButton {
                            objectName: "videoOlder"
                            icon: "chevron-left"
                            tip: qsTr("Older version (Alt+Left)")
                            enabled: vv.ver > 1
                            opacity: enabled ? 1 : 0.3
                            onClicked: vv.goTo(vv.ver - 1)
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            textFormat: Text.PlainText
                            text: "v" + vv.ver + " / " + vv.latest
                            color: Ui.text
                            font.family: Ui.mono
                            font.pixelSize: Ui.fontSmall
                            leftPadding: 2; rightPadding: 2
                        }
                        IconButton {
                            objectName: "videoNewer"
                            icon: "chevron-right"
                            tip: qsTr("Newer version (Alt+Right)")
                            enabled: vv.ver < vv.latest
                            opacity: enabled ? 1 : 0.3
                            onClicked: vv.goTo(vv.ver + 1)
                        }
                    }
                    IconButton {
                        id: downloadButton
                        objectName: "videoDownload"
                        visible: !deleteArmed.on
                        icon: "download"
                        tip: downloadMenu.visible ? "" : qsTr("Download")
                        onClicked: downloadMenu.open()
                        VideoDownloadMenu {
                            id: downloadMenu
                            y: downloadButton.height + 6
                            x: downloadButton.width - width
                            viewer: vv
                        }
                    }
                    IconButton {
                        objectName: "videoDelete"
                        visible: !deleteArmed.on
                        icon: "trash-2"
                        hoverTint: Ui.bad
                        tip: qsTr("Delete this video")
                        onClicked: { deleteArmed.on = true; disarm.restart() }
                    }
                    PrimaryButton {
                        id: deleteArmed
                        property bool on: false
                        property bool busy2: false
                        visible: on
                        text: qsTr("Delete for good")
                        tone: Ui.bad
                        busy: busy2
                        onClicked: {
                            busy2 = true
                            const id = vv.aid
                            vv.deleting = id
                            backend.request("POST", "/projects/" + (vv.art.project_id || backend.projectId) + "/artifacts/delete", { ids: [id] }, (err) => {
                                deleteArmed.busy2 = false
                                deleteArmed.on = false
                                vv.deleting = ""
                                if (err) { vv.toast.show(qsTr("Couldn't delete: %1").arg(err)); return }
                                if (id === vv.aid) vv.close() // (first: the user's own delete needs no "was deleted")
                                backend.artifactsAreGone([id]) // (its card, its notes; the server's event says the same)
                            })
                        }
                        Timer { id: disarm; interval: 3500; onTriggered: deleteArmed.on = false }
                    }
                    IconButton {
                        objectName: "videoFullWindow"
                        visible: !deleteArmed.on
                        icon: "app-window"
                        active: vv.fullWindow
                        tip: vv.fullWindow ? qsTr("Back to the large view") : qsTr("Full window")
                        onClicked: vv.fullWindow = !vv.fullWindow
                    }
                    CloseButton { objectName: "videoClose"; onClicked: vv.close() }
                }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Ui.line }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                // ---- left: tools, stage, transport ----
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 0

                    Rectangle { // the tools
                        visible: !vv.fullscreen
                        Layout.fillWidth: true
                        implicitHeight: 40
                        color: Ui.sidebar
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            spacing: 10
                            Segmented {
                                objectName: "videoTools"
                                small: true
                                cellMin: 76
                                enabled: vv.newest
                                options: [{ key: "point", label: qsTr("Point"), icon: "crosshair" }, { key: "area", label: qsTr("Area"), icon: "square-dashed" }]
                                current: vv.tool
                                onPicked: (k) => { vv.tool = k; vv.blurField() }
                            }
                            Rectangle { implicitWidth: 1; implicitHeight: 18; color: Ui.line }
                            PrimaryButton {
                                objectName: "videoMarkRange"
                                quiet: true
                                flat: !vv.rangeMode && !vv.hasRange
                                implicitHeight: 26
                                icon: "move-horizontal"
                                text: qsTr("Mark a range")
                                enabled: vv.newest && vv.previewUrl !== ""
                                color: vv.rangeMode || vv.hasRange ? Ui.accentSoft : "transparent"
                                onClicked: {
                                    vv.blurField()
                                    if (vv.rangeMode || vv.hasRange) vv.clearRange()
                                    else vv.rangeMode = true
                                }
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("Drag on the scrubber, or I and O at the playhead; X clears")
                                ToolTip.delay: 500
                            }
                            Text {
                                objectName: "videoHint"
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignRight
                                elide: Text.ElideLeft
                                textFormat: Text.PlainText
                                text: vv.sentTo !== "" && vv.sentVer === vv.ver && vv.drafts.length === 0 && !vv.draft ? ""
                                    : vv.draft ? qsTr("Type what should change, then Enter")
                                    : vv.hasRange ? qsTr("Range %1 · Esc clears").arg(Ui.videoClock(vv.rangeFrom) + "–" + Ui.videoClock(vv.rangeTo))
                                    : vv.rangeMode ? qsTr("Drag on the scrubber to mark the range")
                                    : vv.newest ? (vv.tool === "point" ? qsTr("Click on the video to point at a spot") : qsTr("Drag on the video to mark an area, or click for a spot")) : ""
                                color: Ui.muted
                                font.pixelSize: Ui.fontSmall
                            }
                        }
                    }

                    Item { // the stage, with its banners and states over it
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        VideoStage {
                            id: stage
                            objectName: "videoStage"
                            anchors.fill: parent
                            source: vv.previewUrl
                            fps: vv.fps
                            duration: vv.duration
                            shapes: vv.shownShapes
                            draft: vv.draft
                            tool: vv.tool
                            drawEnabled: vv.newest && vv.previewUrl !== "" && !vv.fullscreen
                            onDrawStarted: if (stage.playing) stage.player.pause()
                            onDrafted: (s) => {
                                vv.draft = s
                                if (vv.editingUid === "") Qt.callLater(() => field.forceActiveFocus())
                            }
                            onDecodeFailed: (why) => { vv.decodeError = true; vv.loadError = why || qsTr("The player can't decode this file.") }
                        }
                        Image { // while the preview comes: the poster
                            anchors.fill: parent
                            anchors.margins: 12
                            visible: vv.loading || vv.loadError !== ""
                            source: vv.man && vv.man.poster ? backend.posterUrl(vv.man.poster.sha) : ""
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                            opacity: vv.loadError !== "" ? 0.25 : 0.6
                        }
                        Column { // loading
                            objectName: "videoLoading"
                            anchors.centerIn: parent
                            visible: vv.loading
                            spacing: 12
                            Item {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: 56; height: 56
                                Rectangle { anchors.fill: parent; radius: 28; color: Qt.rgba(0, 0, 0, 0.45) }
                                ProgressRing { anchors.fill: parent; value: vv.total > 0 ? vv.received / vv.total : -1 }
                            }
                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: loadText.implicitWidth + 20; height: loadText.implicitHeight + 10
                                radius: 6
                                color: Qt.rgba(0, 0, 0, 0.55)
                                Text { id: loadText; anchors.centerIn: parent; textFormat: Text.PlainText; text: vv.loadLine; color: "white"; font.pixelSize: Ui.fontSmall + 1 }
                            }
                        }
                        Rectangle { // failed
                            objectName: "videoError"
                            anchors.centerIn: parent
                            visible: vv.loadError !== ""
                            width: Math.min(parent.width - 48, 420)
                            height: errCol.implicitHeight + 32
                            radius: Ui.radius
                            color: Ui.surface
                            border.color: Ui.line
                            Column {
                                id: errCol
                                x: 16; y: 16
                                width: parent.width - 32
                                spacing: 8
                                Row {
                                    spacing: 8
                                    Icon { name: "circle-alert"; size: 16; color: Ui.bad; anchors.verticalCenter: parent.verticalCenter }
                                    Text { textFormat: Text.PlainText; text: qsTr("Couldn't load the video"); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                                }
                                Text { width: parent.width; textFormat: Text.PlainText; text: vv.loadError; color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap }
                                Row {
                                    spacing: 8
                                    PrimaryButton { text: qsTr("Try again"); quiet: true; implicitHeight: 28; onClicked: vv.loadPreview() }
                                    PrimaryButton {
                                        visible: vv.decodeError
                                        text: qsTr("Download the file instead")
                                        quiet: true; flat: true; implicitHeight: 28
                                        onClicked: downloadMenu.open()
                                    }
                                }
                            }
                        }
                        Column { // banners over the top of the stage
                            anchors.left: parent.left; anchors.right: parent.right
                            Banner { // an older version
                                objectName: "videoOlderBanner"
                                visible: !vv.newest && vv.newVersion === 0
                                text: qsTr("Viewing an older version, newest is v%1. Only the newest keeps its full-quality file.").arg(vv.latest)
                                action: qsTr("Go to the newest")
                                onActed: vv.goNewest()
                            }
                            Banner {
                                objectName: "videoNewBanner"
                                visible: vv.newVersion > vv.ver
                                text: qsTr("Version %1 is ready").arg(vv.newVersion)
                                action: qsTr("Show")
                                onActed: vv.goTo(vv.newVersion)
                            }
                            Banner {
                                objectName: "videoQuestionBanner"
                                visible: vv.asked
                                warn: true
                                text: qsTr("The agent has a question")
                                action: qsTr("Answer")
                                onActed: {
                                    const id = vv.to.id
                                    vv.close()
                                    backend.selectThread(id)
                                }
                            }
                        }
                        MouseArea { // fullscreen: the pointer brings the bar back
                            anchors.fill: parent
                            visible: vv.fullscreen
                            hoverEnabled: true
                            acceptedButtons: Qt.NoButton
                            onPositionChanged: { vv.barShown = true; barTimer.restart() }
                        }
                    }

                    VideoTransport { // play, steps, time, scrubber, speed, volume, fullscreen
                        id: transport
                        Layout.fillWidth: true
                        viewer: vv
                        stage: stage
                        // (in fullscreen it fades and keeps its room: the picture doesn't jump)
                        opacity: !vv.fullscreen || vv.barShown ? 1 : 0
                        Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                        HoverHandler { onPointChanged: if (vv.fullscreen) { vv.barShown = true; barTimer.restart() } }
                    }
                }

                // ---- right: the changes ----
                Rectangle {
                    id: rightPanel
                    visible: !vv.fullscreen
                    Layout.fillHeight: true
                    Layout.preferredWidth: vv.width < 1100 ? 300 : 360
                    color: Ui.surface
                    Rectangle { width: 1; height: parent.height; color: Ui.line }
                    ColumnLayout {
                        id: panel
                        anchors.fill: parent
                        anchors.leftMargin: 1
                        spacing: 0
                        RowLayout { // its header
                            Layout.fillWidth: true
                            Layout.preferredHeight: 44
                            Layout.leftMargin: 14
                            Layout.rightMargin: 12
                            Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: qsTr("Changes"); color: Ui.strong; font.pixelSize: Ui.fontBody + 1; font.weight: Font.DemiBold }
                            Chip { objectName: "videoChangesCount"; text: String(vv.drafts.length); tint: vv.drafts.length ? Ui.accent : Ui.muted; filled: vv.drafts.length > 0 }
                        }
                        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
                        ListView {
                            id: list
                            objectName: "videoNotesList"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            spacing: 8
                            topMargin: 12; bottomMargin: 12
                            leftMargin: 12; rightMargin: 12
                            boundsBehavior: Flickable.StopAtBounds
                            model: vv.drafts
                            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                            property int dragFrom: -1
                            property int dragTo: -1
                            header: VideoChangesHeader { width: list.width - 24; viewer: vv }
                            delegate: VideoNoteCard {
                                required property var modelData
                                required property int index
                                width: list.width - 24
                                note: modelData
                                number: index + 1
                                aspect: vv.aspect
                                current: (stage.time, vv.isCurrent(modelData))
                                editing: vv.editingUid === modelData.uid
                                readOnly: !vv.newest
                                opacity: list.dragFrom === index ? 0.5 : 1
                                onSeekRequested: vv.seekNote(index, false)
                                onEditRequested: vv.startEdit(index)
                                onRemoveRequested: vv.removeNote(index)
                                onEditSaved: (t) => vv.saveEdit(t)
                                onEditCancelled: vv.cancelEdit()
                                onMoveRequested: (by) => { const to = index + by; vv.moveNote(index, to); Qt.callLater(() => { const it = list.itemAtIndex(to); if (it) it.forceActiveFocus() }) }
                                onGripPressed: (y) => { list.dragFrom = index; list.dragTo = index }
                                onGripMoved: (y) => { const i = list.indexAt(20, y); if (i >= 0) list.dragTo = i }
                                onGripReleased: { // (reset first: the move rebuilds the list, this card's handler with it)
                                    const from = list.dragFrom, to = list.dragTo
                                    list.dragFrom = -1
                                    list.dragTo = -1
                                    vv.moveNote(from, to)
                                }
                            }
                            Rectangle { // where a dragged note goes
                                readonly property var target: list.dragTo >= 0 && list.dragTo !== list.dragFrom ? list.itemAtIndex(list.dragTo) : null
                                visible: !!target
                                x: 12; width: list.width - 24; height: 2
                                y: target ? target.y - list.contentY + (list.dragTo > list.dragFrom ? target.height + 3 : -5) : 0
                                color: Ui.accent
                                z: 5
                            }
                            Text { // nothing yet
                                anchors.centerIn: parent
                                width: parent.width - 48
                                visible: vv.drafts.length === 0 && !list.headerItem.hasContent
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: Text.Wrap
                                textFormat: Text.PlainText
                                text: vv.newest ? qsTr("Pause where something should change, type what, press Enter. Click the video to point at a spot, or drag to mark an area.")
                                                : qsTr("Notes go on the newest version.")
                                color: Ui.muted
                                font.pixelSize: Ui.fontSmall + 1
                                lineHeight: 1.2
                            }
                        }

                        // ---- the footer: the note field and Send ----
                        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
                        Item {
                            id: footer
                            Layout.fillWidth: true
                            implicitHeight: foot.implicitHeight + 24
                            ColumnLayout {
                                id: foot
                                x: 12; y: 12
                                width: parent.width - 24
                                spacing: 8
                                Rectangle { // where the note will point
                                    objectName: "videoPositionChip"
                                    visible: vv.newest
                                    implicitWidth: posText.implicitWidth + 14
                                    implicitHeight: 20
                                    radius: 4
                                    color: Ui.accentSoft
                                    Text { id: posText; anchors.centerIn: parent; textFormat: Text.PlainText; text: vv.position; color: Ui.accentInk; font.family: Ui.mono; font.pixelSize: Ui.fontSmall }
                                }
                                Rectangle {
                                    Layout.fillWidth: true
                                    implicitHeight: Math.min(160, Math.max(64, field.implicitHeight + 4))
                                    radius: Math.max(Ui.smallRadius, 6)
                                    color: Ui.bg
                                    border.color: field.activeFocus ? Ui.accent : Ui.line
                                    opacity: vv.newest ? 1 : 0.6
                                    ScrollView {
                                        anchors.fill: parent
                                        anchors.margins: 2
                                        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                        TextArea {
                                            id: field
                                            objectName: "videoNoteField"
                                            enabled: vv.newest && vv.editingUid === ""
                                            Text { // (Material hides its own placeholder in a background-less field)
                                                textFormat: Text.PlainText
                                                visible: field.text === "" && !field.preeditText
                                                x: field.leftPadding
                                                y: field.topPadding
                                                width: field.width - field.leftPadding - field.rightPadding
                                                wrapMode: Text.Wrap
                                                // (whenever the field is empty: what a mark is for, before the note is written)
                                                objectName: "videoNoteHint"
                                                text: vv.newest ? qsTr("Marks show where; your note says what to do.") : qsTr("Notes go on the newest version")
                                                color: Ui.muted
                                                font: field.font
                                            }
                                            color: Ui.strong
                                            font.pixelSize: Ui.fontBody
                                            wrapMode: TextEdit.Wrap
                                            selectionColor: Ui.selection
                                            leftPadding: 8; rightPadding: 8; topPadding: 8; bottomPadding: 8
                                            background: null
                                            Accessible.name: qsTr("Note")
                                            onTextChanged: {
                                                if (text !== "" && stage.playing) stage.player.pause() // (the first key pauses)
                                                typingKeeper.restart()
                                            }
                                            // (kept soon after the last key: quitting the app with the viewer open loses nothing)
                                            Timer { id: typingKeeper; interval: 600; onTriggered: if (vv.opened) vv.keepTyping() }
                                            Mentions {
                                                id: tokens
                                                document: field.textDocument
                                                known: backend.models.map(m => m.id)
                                                checkKnown: backend.modelsLoaded
                                                tint: Ui.accent
                                                fill: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.18)
                                                goneTint: Ui.bad
                                                goneUnderline: Ui.bad
                                            }
                                            Keys.onPressed: (e) => {
                                                if (picker.handleKey(e))
                                                    return
                                                if ((e.key === Qt.Key_Backspace || e.key === Qt.Key_Delete)) { // a token goes whole
                                                    const r = tokens.deleteRange(field.cursorPosition, field.selectionStart, field.selectionEnd, e.key === Qt.Key_Backspace)
                                                    if (r.start >= 0) {
                                                        field.remove(r.start, r.end)
                                                        field.cursorPosition = r.start
                                                        e.accepted = true
                                                    }
                                                    return
                                                }
                                                if ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter) && (e.modifiers & Qt.ControlModifier)) {
                                                    e.accepted = true
                                                    vv.send()
                                                } else if ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter) && !(e.modifiers & Qt.ShiftModifier)) {
                                                    e.accepted = true
                                                    vv.addNote()
                                                }
                                            }
                                        }
                                    }
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    Text {
                                        objectName: "videoSendStatus"
                                        Layout.fillWidth: true
                                        textFormat: Text.PlainText
                                        wrapMode: Text.Wrap
                                        maximumLineCount: 3
                                        elide: Text.ElideRight
                                        text: vv.sendError !== "" ? qsTr("Couldn't send. Your changes are kept.")
                                            // (notes left on a version a newer one overtook: still sent, as notes on theirs)
                                            : !vv.newest && vv.drafts.length > 0 ? qsTr("These notes are on version %1; the agent will match them to the newest.").arg(vv.ver)
                                            : vv.sentTo !== "" && vv.sentVer === vv.ver && vv.drafts.length === 0 ? qsTr("Sent to %1. The next version will show here.").arg(vv.sentTo) + vv.chatWord()
                                            : !vv.to.id ? qsTr("No chat to send to") : ""
                                        color: vv.sendError !== "" ? Ui.bad : Ui.muted
                                        font.pixelSize: Ui.fontSmall
                                        ToolTip.visible: vv.sendError !== "" && errHover.hovered
                                        ToolTip.text: vv.sendError
                                        HoverHandler { id: errHover }
                                    }
                                    PrimaryButton {
                                        objectName: "videoAddNote"
                                        quiet: true
                                        implicitHeight: 28
                                        text: qsTr("Add note")
                                        enabled: field.text.trim() !== "" && vv.newest && vv.previewUrl !== ""
                                        onClicked: vv.addNote()
                                    }
                                }
                                PrimaryButton {
                                    id: sendButton
                                    objectName: "videoSend"
                                    Layout.fillWidth: true
                                    icon: vv.sending ? "" : "send"
                                    enabled: vv.pendingCount > 0 && vv.to.id !== "" && !tokensGone
                                    readonly property bool tokensGone: backend.modelsLoaded && tokens.mentions.some(m => !backend.models.some(x => x.id === m.model_id))
                                    text: vv.sending ? qsTr("Sending…") : vv.sendError !== "" ? qsTr("Try again")
                                        : vv.to.id === "" ? qsTr("Send changes")
                                        : vv.pendingCount === 0 ? qsTr("Send changes to %1").arg(titleFit.elidedText)
                                        : qsTr("Send %n change(s) to %1", "", vv.pendingCount).arg(titleFit.elidedText)
                                    TextMetrics {
                                        id: titleFit
                                        font.pixelSize: Ui.fontBody
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideMiddle
                                        elideWidth: Math.max(60, sendButton.width - 200)
                                        text: vv.to.title || ""
                                    }
                                    onClicked: vv.send()
                                    Spinner { anchors.left: parent.left; anchors.leftMargin: 14; anchors.verticalCenter: parent.verticalCenter; size: 14; running: vv.sending; tint: Ui.accentText }
                                    ToolTip.visible: hovered && !vv.sending
                                    ToolTip.text: qsTr("Ctrl+Enter")
                                    ToolTip.delay: 600
                                }
                            }
                            MentionPicker { // @model in a note: the mentions go with the message
                                id: picker
                                parent: rightPanel // (its list opens above the footer, over the notes)
                                anchors.fill: parent
                                input: field
                                card: foot
                                tracker: tokens
                                coordinator: vv.to.coordinator
                                current: vv.to.model
                            }
                        }
                    }
                }
            }
        }
        Toast { id: toast }
    }
    property alias toast: toast
    property alias stage: stage
    // the chat's state after a send, in a few words
    function chatWord() {
        if (!sentToId)
            return ""
        const s = (backend.rawThreads, backend.chatState(sentToId))
        return s === "working" ? " " + qsTr("It's working on it.") : s === "needs" ? " " + qsTr("It's waiting for you.") : s === "queued" ? " " + qsTr("It's queued.") : ""
    }

    // a strip across the top of the stage: a word and one action
    component Banner: Rectangle {
        id: bn
        property string text: ""
        property string action: ""
        property bool warn: false
        signal acted()
        width: parent ? parent.width : 0
        height: visible ? 34 : 0
        color: warn ? Qt.tint(Ui.sidebar, Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.22)) : Qt.tint(Ui.sidebar, Ui.accentSoft)
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 10
            spacing: 10
            Icon { name: bn.warn ? "circle-help" : "info"; size: 14; color: bn.warn ? Ui.ink(Ui.warn) : Ui.accentInk }
            Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: bn.text; elide: Text.ElideRight; color: Ui.strong; font.pixelSize: Ui.fontSmall + 1 }
            PrimaryButton { implicitHeight: 24; quiet: true; text: bn.action; onClicked: bn.acted() }
        }
    }
    // a ring that fills (value 0…1; -1 turns)
    component ProgressRing: Item {
        id: pr
        property real value: -1
        Spinner { anchors.centerIn: parent; size: parent.width - 8; running: pr.value < 0; tint: "white" }
        Canvas {
            anchors.fill: parent
            visible: pr.value >= 0
            property real v: pr.value
            onVChanged: requestPaint()
            onPaint: {
                const c = getContext("2d")
                c.reset()
                const r = width / 2 - 4
                c.lineWidth = 3
                c.strokeStyle = "rgba(255,255,255,0.25)"
                c.beginPath(); c.arc(width / 2, height / 2, r, 0, Math.PI * 2); c.stroke()
                c.strokeStyle = "white"
                c.lineCap = "round"
                c.beginPath(); c.arc(width / 2, height / 2, r, -Math.PI / 2, -Math.PI / 2 + Math.PI * 2 * Math.max(0.02, v)); c.stroke()
            }
        }
    }
}
