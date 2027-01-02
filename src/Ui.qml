pragma Singleton
import QtQuick
import QtQuick.Controls

// Design tokens. Colours come from the live Omarchy theme; motion is short and
// eased so the app feels quick rather than animated for its own sake.
QtObject {
    readonly property color bg: theme.background
    readonly property color sidebar: theme.sunken
    readonly property color surface: theme.surface
    readonly property color raised: Qt.lighter(theme.surface, 1.12)
    // (a mid-tone one, on which the theme's own text doesn't read, taken towards the ground)
    readonly property color selection: {
        const c = Qt.alpha(theme.selection, 1), words = Qt.alpha(theme.foreground, 1)
        let m = c
        if (contrast(c, words) >= 4.5 || contrast(bg, words) < 6) return c // (faint words are raised instead)
        for (let t = 0.1; t <= 0.8 && contrast(m, words) < 6; t += 0.1)
            m = Qt.rgba(c.r + (bg.r - c.r) * t, c.g + (bg.g - c.g) * t, c.b + (bg.b - c.b) * t, 1)
        return m
    }
    readonly property color lit: Qt.rgba(text.r, text.g, text.b, 0.08) // a row under the pointer, on raised (selection is nearly that colour)
    readonly property color fill: Qt.alpha(theme.foreground, 0.08)     // quiet buttons, chips, a row of choices
    readonly property color fillHot: Qt.alpha(theme.foreground, 0.14) // under the pointer, or picked
    readonly property color line: Qt.rgba(lineBase.r, lineBase.g, lineBase.b, 0.55)
    readonly property color lineBase: theme.line
    // What is read: the theme's own colours, taken towards black or white until they read (4.5:1)
    // on every ground the app puts them on. Themes differ widely; most are left as they are.
    readonly property var grounds: [bg, surface, raised, selection].concat(theme.translucent ? [glassWorst] : [])
    readonly property var picked: grounds.filter(g => g !== selection).map(g => Qt.tint(g, fillHot))
    // a chip or a key on a picked row, the picked one of a segmented control
    readonly property var stacked: [Qt.tint(selection, fill)].concat(...[bg, surface, raised].map(g => [Qt.tint(Qt.tint(g, fillHot), fill), Qt.tint(Qt.tint(g, fill), fillHot)]))
    readonly property color text: readable(theme.foreground, grounds.concat(picked))
    readonly property color strong: readable(theme.strong, grounds.concat(picked))
    readonly property color muted: readable(theme.muted, grounds.concat([bg, surface, raised].map(g => Qt.tint(g, fill))), text)
    readonly property color mutedPicked: readable(muted, picked, text)
    readonly property color mutedChip: readable(muted, picked.concat(stacked))
    function mutedOn(isPicked) { return isPicked ? mutedPicked : muted }
    function chipFill(c) { return Qt.alpha(c, 0.14) }
    function chipInk(c) { return Qt.colorEqual(c, muted) ? mutedChip : Qt.colorEqual(c, text) ? strong : c }
    // the tooltip's ground (a step above a modal; white in a light theme) and its text
    readonly property color tipGround: light ? "#ffffff" : Qt.lighter(theme.surface, 1.35)
    readonly property color tipInk: readable(theme.foreground, [tipGround])
    readonly property string docs: "https://github.com/Sh1d0w/switchboard-core/blob/main/docs/site/"
    readonly property color accent: theme.accent
    readonly property color accentSoft: Qt.rgba(accent.r, accent.g, accent.b, 0.14)
    readonly property color accentText: theme.accentForeground
    readonly property color accentInk: tinted(accent) // the accent as words and icons (a yellow on white doesn't read)
    readonly property color ok: tinted(theme.green)
    readonly property color warn: tinted(theme.yellow)
    readonly property color bad: tinted(theme.red)
    readonly property color link: tinted(theme.cyan)
    readonly property color agent: tinted(theme.magenta)

    // the corners: these four, or a capsule (height / 2) for buttons, tabs and pills
    readonly property int thumbCorner: 6   // thumbnails, tags, keys
    readonly property int rowCorner: 8     // rows and fields
    readonly property int cardCorner: 14   // cards and menus
    readonly property int windowCorner: 16 // dialogs

    function cornerFor(height) { return height < 44 ? rowCorner : cardCorner } // (a card of one line is a row)

    readonly property int fontSmall: 12
    readonly property int fontBody: 13
    readonly property int fontLarge: 15
    readonly property int fontTitle: 17
    readonly property int fontHead: 22
    readonly property string mono: "monospace"

    // ---- pages in the main area ----
    readonly property int pageMargin: 24
    readonly property int pageBar: 64     // the title's row
    readonly property int pageColumn: 760 // the widest a column of text or fields gets (the chat's too)
    function pageEdge(width) { return width < 800 ? 20 : 32 } // beside a column in a pane this wide

    // ---- modals (ModalFrame.qml) ----
    readonly property int modalMargin: 24
    readonly property int modalHeight: 720
    readonly property int modalIn: 200
    readonly property int modalOut: 120
    function modalWidth(size) { return ({ small: 440, medium: 640, large: 960, viewer: 1600 })[size] || 640 }
    property var openModals: []     // the last one is on top
    readonly property int modals: openModals.length // (buttons and rows are Tab stops while there is one)
    property bool pageTabs: false   // so they are on the Work tab and on a piece over the Dashboard
    readonly property bool tabStops: modals > 0 || pageTabs
    property bool keyFocus: false   // the focus was moved with the keyboard (its ring shows)
    readonly property bool showsFocus: keyFocus || !tabStops // (a click hides it there)
    // Tab leaving a text box (which keeps the key to itself); outside a modal it types a tab
    function tabOn(from, forward, e) {
        if (modals === 0 && !pageTabs) { e.accepted = false; return }
        keyFocus = true
        from.nextItemInFocusChain(forward).forceActiveFocus(forward ? Qt.TabFocusReason : Qt.BacktabFocusReason)
    }
    // whether the keyboard is on something inside `item` (a row's buttons show for it as for the pointer)
    function keyedIn(item, focused) { return keyFocus && within(item, focused) }
    function within(item, focused) {
        for (let p = focused; p; p = p.parent) if (p === item) return true
        return false
    }
    // whether the focus is only away (in a dialog, a menu or on the window itself) and comes back
    function focusAway(view, focused) { return !focused || focused === view.Window.contentItem || within(view.Overlay.overlay, focused) }
    // Scrolls `view` to the control Tab came to; a tall one that shows in half of it already stays as it is
    function bringIn(view, item) {
        const y = item.mapToItem(view.contentItem, 0, 0).y, end = y + item.height
        const top = view.contentY, bottom = top + view.height, low = view.originY || 0
        const tall = item.height + 16 > view.height
        if (tall && Math.min(end, bottom) - Math.max(y, top) >= view.height / 2) return
        const to = tall || y - 8 < top ? y - 8 : end + 8 > bottom ? end + 8 - view.height : top
        view.contentY = Math.max(low, Math.min(to, low + Math.max(0, view.contentHeight - view.height)))
    }

    // ---- translucency ----
    // Menus and dialogs show the window's content blurred (Glass.qml), until two in a row opened
    // too slowly here. The sidebar shows the desktop, while the compositor blurs it (theme.blur).
    // Settings › Chat turns both off.
    property int slowGlass: 0
    readonly property bool glass: theme.translucent && slowGlass < 2
    readonly property real glassTint: 0.84
    readonly property real glassFlat: 0.7
    readonly property color glassWorst: { // raised over the least like it that can be behind
        const v = light ? glassFlat : 1 - glassFlat, t = 1 - glassTint
        return Qt.rgba(raised.r * glassTint + v * t, raised.g * glassTint + v * t, raised.b * glassTint + v * t, 1)
    }
    function glassPace(ms) { slowGlass = ms > 40 ? slowGlass + 1 : 0 }
    readonly property color sidebarGlass: Qt.alpha(sidebar, theme.blur ? 0.8 : 1)

    // marks drawn on someone else's page, light or dark (any theme: the page doesn't follow it)
    readonly property color pageInk: "#101321"
    readonly property color pageHalo: "white"
    readonly property bool still: theme.reducedMotion // the desktop asks for reduced motion
    readonly property int fast: 120
    readonly property int normal: 200
    // Qt 6.9+ draws shadows with RectangularShadow; older Qt (agents' Debian 13 containers
    // have 6.8) gets SoftShadow's MultiEffect version. Asked once, without an error on screen.
    readonly property bool rectangularShadow: {
        try {
            const probe = Qt.createQmlObject("import QtQuick.Effects\nRectangularShadow {}", this, "probe")
            probe.destroy()
            return true
        } catch (e) {
            return false
        }
    }
    readonly property int slow: 320
    readonly property int tileDecode: 480 // the width small picture tiles decode at (one, so the viewer finds a chat's copy in memory)

    function fileSize(bytes) {
        if (bytes >= 1073741824) return qsTr("%1 GB").arg((bytes / 1073741824).toFixed(1))
        if (bytes >= 1048576) return qsTr("%1 MB").arg((bytes / 1048576).toFixed(1))
        if (bytes >= 1024) return qsTr("%1 KB").arg(Math.round(bytes / 1024))
        return qsTr("%1 bytes").arg(bytes)
    }
    // How much of a download is here, in its size's own unit: "1.2 of 4.9 MB"
    function sizeOf(received, total) {
        const unit = total >= 1073741824 ? 1073741824 : total >= 1048576 ? 1048576 : total >= 1024 ? 1024 : 1
        const got = Math.min(received, total) / unit
        return qsTr("%1 of %2").arg(unit > 1024 ? got.toFixed(1) : Math.round(got)).arg(fileSize(total))
    }
    // Images the app shows as pictures. SVG is shown as a file: it's markup, and may come
    // from an agent. The mime is matched however it is cased, as Android's Blobs match it.
    function isImage(mime) {
        return ["image/png", "image/jpeg", "image/gif", "image/webp", "image/bmp"].indexOf(String(mime).split(";")[0].trim().toLowerCase()) >= 0
    }
    // A limit as a sentence says it: "4 GB", "20 MB" (no ".0" for a whole one)
    function limitSize(bytes) {
        const one = (v) => { const t = v.toFixed(1); return t.endsWith(".0") ? t.slice(0, -2) : t }
        return bytes >= 1073741824 ? qsTr("%1 GB").arg(one(bytes / 1073741824)) : qsTr("%1 MB").arg(one(bytes / 1048576))
    }
    // The time an upload or download still needs, in words (seconds; < 0 unknown: "")
    function timeLeft(seconds) {
        if (!(seconds >= 0)) return ""
        if (seconds < 60) return qsTr("less than a minute left")
        const min = Math.round(seconds / 60)
        if (min < 60) return qsTr("about %1 min left").arg(min)
        const h = Math.floor(min / 60), m = min % 60
        return m === 0 ? qsTr("about %1 h left").arg(h) : qsTr("about %1 h %2 min left").arg(h).arg(m)
    }
    // A time in a video: m:ss.t under an hour, h:mm:ss from one (VideoReview::clock: a note's
    // time in the message reads the same)
    function videoClock(seconds) {
        const ms = Math.max(0, Math.round((Number(seconds) || 0) * 1000))
        const tenths = Math.floor((ms + 50) / 100)
        const two = (n) => (n < 10 ? "0" : "") + n
        if (tenths < 36000)
            return Math.floor(tenths / 600) + ":" + two(Math.floor(tenths % 600 / 10)) + "." + (tenths % 10)
        const s = Math.floor((ms + 500) / 1000)
        return Math.floor(s / 3600) + ":" + two(Math.floor(s % 3600 / 60)) + ":" + two(s % 60)
    }
    // A video artifact's manifest (its content, switchboard-core: docs/site/reference/client-contract.md,
    // "Video artifacts"), or null when it isn't one. Read once per version and kept for the session
    // (a version never changes; the cards in a transcript ask for theirs again as they scroll).
    property var videoManifests: ({})
    function videoManifest(content) {
        let m = null
        try { m = JSON.parse(content || "") } catch (e) { return null }
        if (!m || m.sbvideo !== 1 || !m.review || !m.poster || !(m.duration > 0)) return null
        return m
    }
    // Videos the app plays in the chat (an agent's recording, a clip the user sent).
    function isVideo(mime) {
        return ["video/mp4", "video/webm", "video/quicktime", "video/x-matroska"].indexOf(String(mime).split(";")[0].trim().toLowerCase()) >= 0
    }
    // A Git connection as shown in chips and badges: its name, then the account. Connections
    // saved before names existed are called "GitHub"/"GitLab" (or have no name).
    // the server's network, as whoami's network.kind names it (setup's label, or inferred)
    function networkName(kind) {
        return ({ local: qsTr("Local only"), tailscale: "Tailscale", headscale: "Headscale", wireguard: "WireGuard",
                  netbird: "NetBird", zerotier: "ZeroTier", nebula: "Nebula", mesh: qsTr("Mesh"), proxy: qsTr("Reverse proxy") })[kind] || kind
    }
    function connKindName(kind) { return kind === "github" ? "GitHub" : kind === "gitlab" ? "GitLab" : "Git" }
    function connLabel(c) {
        if (!c) return ""
        const name = (c.name || "").trim() || connKindName(c.kind)
        return c.account && name !== c.account ? name + " · " + c.account : name
    }
    // A token's expiry: { state: "" | "soon" | "expired", days }. The server says which
    // (expiry: "soon" is 7 days or fewer); `expires` is unix seconds, 0 or absent for never.
    function tokenExpiry(c, now) {
        if (!c) return { state: "", days: 0 }
        const at = Number(c.expires || 0) * 1000
        const days = at > 0 ? Math.ceil((at - (now || Date.now())) / 86400000) : 0
        return { state: c.expiry === "soon" || c.expiry === "expired" ? c.expiry : "", days: days }
    }
    // Image sizes (sha -> [w, h]) seen this session: an image shown again (a chat reopened, a
    // row scrolled back into view) takes its room at once, before it decodes, for images whose
    // events don't carry their size (older ones). Read at creation only: not bound.
    property var imageSizes: ({})
    function imageSize(sha, w, h) { // [w, h] known for it (0, 0 if not); w and h, when given, are remembered
        if (w > 0 && h > 0 && sha) imageSizes[sha] = [w, h]
        return imageSizes[sha] || [0, 0]
    }
    // An agent's role as shown. Chats started without a role are "agent" ("helper" in older
    // data); their card and header then say just "Agent", not "Agent · agent".
    // project memory's files: the user's rules first, then the facts, notes, the work log
    // (newest month first) and the archive; each kind with its icon
    function memoryRank(p) {
        return p === "RULES.md" ? 0 : p === "MEMORY.md" ? 1 : p.startsWith("work/") ? 3 : p.startsWith("archive/") ? 4 : 2
    }
    function memoryOrder(a, b) {
        const ra = memoryRank(a), rb = memoryRank(b)
        if (ra !== rb) return ra - rb
        return ra === 3 ? b.localeCompare(a) : a.localeCompare(b)
    }
    function memoryIcon(p) {
        return ["shield-check", "book-open", "file-text", "history", "archive"][memoryRank(p)]
    }
    // RULES.md and MEMORY.md are memory's own: edited, never deleted
    function memoryKept(p) { return p === "RULES.md" || p === "MEMORY.md" }
    // a GET /usage row's every token, cache reads and writes too (an older server sends no total)
    function usageTokens(u) { return typeof u.tokens === "number" ? u.tokens : (u.input || 0) + (u.cache_write || 0) + (u.cached || 0) + (u.output || 0) }
    function roleName(role) { return role === "helper" ? "agent" : (role || "") }
    // A connected tool server's state (GET /mcp/servers, GET /projects/{id}/mcp): tint, icon, words
    function mcpLook(s) {
        if (s.status === "connected") return { tint: ok, icon: "circle-check", word: qsTr("Connected") }
        if (s.status === "needs_auth") return { tint: warn, icon: "triangle-alert", word: s.auth === "header" ? qsTr("Key refused") : qsTr("Sign in again") }
        if (s.status === "error") return { tint: bad, icon: "circle-x", word: qsTr("Can't be reached") }
        return { tint: muted, icon: "circle-dot", word: s.auth === "oauth" ? qsTr("Not signed in") : qsTr("Not checked") }
    }
    // A chat's start, step by step (the server's start_phase: startphase.go), in a few words
    function startLabel(s) {
        if (!s || !s.phase)
            return qsTr("Starting")
        switch (s.phase) {
        case "machine": return s.machine ? qsTr("Waiting for %1").arg(s.machine) : qsTr("Waiting for a machine")
        case "image": return s.built ? qsTr("Building image") : qsTr("Checking image")
        case "sending": return qsTr("Sending image")
        case "repos": return qsTr("Fetching repositories")
        case "pulling": return s.total > 0 ? qsTr("Downloading image %1/%2").arg(s.done || 0).arg(s.total) : qsTr("Downloading image")
        case "building": return qsTr("Building image")
        case "workspace": return s.total > 0 ? qsTr("Copying repositories %1/%2").arg(s.done || 0).arg(s.total) : qsTr("Preparing workspace")
        case "agent": return qsTr("Starting agent")
        }
        return qsTr("Starting")
    }
    // Every label startLabel may give (but a machine's own name), with the widest figures: the
    // status pill is sized for them. A phase added above goes in this list too.
    function startWords() {
        const out = ["", "machine", "image", "sending", "repos", "pulling", "building", "workspace", "agent"].map(p => startLabel({ phase: p }))
        out.push(startLabel({ phase: "image", built: true }), startLabel({ phase: "pulling", done: 88, total: 88 }),
                 startLabel({ phase: "workspace", done: 88, total: 88 }))
        return out
    }
    // m:ss (h:mm:ss past an hour) of a span in ms
    function clock(ms) {
        const t = Math.max(0, Math.floor(ms / 1000)), h = Math.floor(t / 3600), m = Math.floor(t % 3600 / 60), sec = t % 60
        const pad = (n) => (n < 10 ? "0" : "") + n
        return h > 0 ? h + ":" + pad(m) + ":" + pad(sec) : m + ":" + pad(sec)
    }
    function agentLabel(role) {
        const r = roleName(role)
        return r === "" || r === "agent" ? qsTr("Agent") : qsTr("Agent · %1").arg(r)
    }
    // Icons (names from src/icons) for what a tool call does and for an artifact's kind.
    function toolIcon(kind) {
        return ({ execute: "square-terminal", edit: "pencil", read: "file-text", search: "search", fetch: "globe", delete: "trash-2" })[kind] || "wrench"
    }
    function artifactIcon(kind) {
        return ({ plan: "list-todo", markdown: "file-text", code: "file-code", html: "app-window", mermaid: "workflow", video: "film" })[kind] || "file"
    }
    // A pull or merge request's state as words, icon and tint: Draft, Open, Merged, Closed.
    function prLook(state, draft) {
        if (state === "merged") return { text: qsTr("Merged"), icon: "git-merge", tint: agent }
        if (state === "closed") return { text: qsTr("Closed"), icon: "git-pull-request-closed", tint: bad }
        if (draft) return { text: qsTr("Draft"), icon: "git-pull-request-draft", tint: text }
        return { text: qsTr("Open"), icon: "git-pull-request", tint: ok }
    }
    readonly property bool light: bg.hslLightness > 0.5
    // whether two colours are too close to tell two things apart by (themes share some)
    function alike(a, b) { return Math.abs(a.r - b.r) + Math.abs(a.g - b.g) + Math.abs(a.b - b.b) < 0.3 }
    function contrast(a, b) {
        const lum = (c) => {
            const f = (x) => x <= 0.04045 ? x / 12.92 : Math.pow((x + 0.055) / 1.055, 2.4)
            return 0.2126 * f(c.r) + 0.7152 * f(c.g) + 0.0722 * f(c.b)
        }
        const la = lum(a), lb = lum(b)
        return (Math.max(la, lb) + 0.05) / (Math.min(la, lb) + 0.05)
    }
    // c, mixed towards `end` (black or white, by the theme) until it reads on every ground
    function readable(color, on, end, chipsOn) {
        const c = Qt.alpha(color, 1) // (a theme's are strings)
        const to = end || Qt.color(light ? "black" : "white")
        for (let t = 0; t < 1; t += 0.05) {
            const m = Qt.rgba(c.r + (to.r - c.r) * t, c.g + (to.g - c.g) * t, c.b + (to.b - c.b) * t, 1)
            if (on.every(g => contrast(m, g) >= 4.5) && (chipsOn || []).every(g => contrast(m, Qt.tint(g, chipFill(m))) >= 4.5)) return m
        }
        return to
    }
    // a fill under the pointer or pressed: a step away from the words on it, so they still read
    function stepped(fill, ink, by) { return ink.hslLightness > fill.hslLightness ? Qt.darker(fill, by) : Qt.lighter(fill, by) }
    // a colour of the theme as words and icons, on the plain grounds and in a chip filled with it
    function tinted(c) { return readable(c, grounds.concat(picked, stacked), undefined, [bg, surface, raised].concat([bg, surface, raised].map(g => Qt.tint(g, fill)))) }
    // A request's status as one glyph, first match wins (also the severity order: rank), with
    // its word; null for none. The dock's pill and the coordinator's Overview panel say the same.
    function prGlyph(pr) {
        if (pr.conflict) return { icon: "triangle-alert", size: 13, tint: bad, rank: 5, word: qsTr("conflicts") }
        if (pr.changes_requested) return { icon: "message-square-diff", size: 13, tint: warn, rank: 4, word: qsTr("changes requested") }
        if (pr.checks === "failing") return { icon: "circle-x", size: 13, tint: bad, rank: 3, word: qsTr("failing") }
        if (pr.checks === "pending") return { icon: "loader", size: 13, tint: warn, rank: 2, word: qsTr("running") }
        if (pr.checks === "passing") return { icon: "circle-check", size: 13, tint: ok, rank: 1, word: qsTr("passing") }
        return null
    }
    // an open request that needs someone: conflicts, changes asked for, or failing checks
    function prTrouble(pr) { return !!(pr.conflict || pr.changes_requested || pr.checks === "failing") }
    // A Needs you item's icon, tint and the word on its button, by kind
    function inboxLook(item) {
        if (item.kind === "question") return { icon: "circle-help", tint: bad, action: qsTr("Answer") }
        if (item.kind === "mcp_auth") return { icon: "log-in", tint: warn, action: qsTr("Sign in") }
        if (item.kind === "automation") return { icon: "calendar-clock", tint: warn, action: qsTr("Open") }
        if (item.kind === "resource") return { icon: "triangle-alert", tint: warn, action: qsTr("Open") }
        return { icon: "shield-check", tint: warn, action: qsTr("Review") }
    }
    // What needs you: in a project, on the server, and all of it (one count for the sidebar and the Dashboard)
    readonly property var workItems: backend.inbox.filter(i => i.kind !== "mcp_auth" && i.kind !== "resource")
    readonly property int needCount: workItems.length + serverItems.length + backend.approvalRequests.length
    // A machine's Docker, Android or browser notice: it shows with the machine (its Resources), not
    // on the Dashboard. A refused token rotation is the Owner's to settle, so it does.
    function machineNotice(item) { return item.kind === "resource" && JSON.parse(item.body || "{}").cause !== "token" }
    // What waits on the server itself, not in a project: a tool's sign-in (one a tool, however many
    // projects use it) and a refused token rotation.
    readonly property var serverItems: {
        const seen = {}
        return backend.inbox.filter(i => {
            if (i.kind !== "mcp_auth") return i.kind === "resource" && !machineNotice(i)
            const id = JSON.parse(i.body || "{}").server_id || i.id
            return seen[id] ? false : (seen[id] = true)
        })
    }
    // Where one of those is settled
    function openServerItem(item) {
        const req = JSON.parse(item.body || "{}")
        if (item.kind === "mcp_auth") { // a project's own server is signed in to in that project's settings
            const srv = backend.mcpServers.find(s => s.id === req.server_id)
            if (srv && srv.project_id) backend.openProjectSettings(srv.project_id, "network")
            else backend.openSettings(1)
        } else if (req.cause === "token") { // a refused token rotation: the Owner's rotate settles it (Security → Machine tokens)
            backend.openSettings(12)
        } else { // a machine's notice: its Resources
            backend.openMachine(req.machine_id || "", "resources")
        }
    }
    // The time left to answer, "4:12"
    function countdown(ms) {
        const s = Math.max(0, Math.ceil(ms / 1000))
        return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0")
    }
    // A Needs you item in one line (the Dashboard's and the Overview panel's rows): a question's
    // first line (its body is prose; an artifact link by its name), an approval's action (its body
    // is the JSON the Needs you sheet renders), a sign-in's server, an automation's notice.
    function inboxTitle(item) {
        let req = null
        if (item.kind !== "question")
            try { req = JSON.parse(item.body || "{}") || {} } catch (e) { req = {} }
        if (!req)
            return (backend.artifactsTotal, backend.artifactNames((item.body || "").split("\n")[0]))
        if (item.kind === "mcp_auth")
            return qsTr("%1 needs you to sign in again").arg(req.server_name || qsTr("A connected tool"))
        if (item.kind === "resource") // (a machine's: Docker for agents can't run there, or couldn't be prepared)
            return req.title || qsTr("Docker for agents needs you")
        if (item.kind === "automation")
            return req.action === "automations_paused" ? qsTr("Automations paused after a restore")
                                                       : qsTr("Automation couldn't start: %1").arg(req.name || "")
        const action = req.action || ""
        if (action === "")
            return qsTr("Approval")
        if (action === "push_branch" || action === "push")
            return req.chat_branch ? qsTr("Approval · push %1").arg(req.chat_branch) : qsTr("Approval · push")
        const names = ({ pr: qsTr("pull request"), pull_request: qsTr("pull request"), open_pull_request: qsTr("pull request"),
                         automation_save: qsTr("an automation"), automation_failed: qsTr("a failed automation"),
                         automations_paused: qsTr("paused automations"), bootstrap_save: qsTr("the bootstrap script"),
                         mcp_call: qsTr("a tool call"), tool: qsTr("a command"), skill_save: qsTr("a skill"),
                         skill_import: qsTr("a skill"), skill_delete: qsTr("deleting a skill"),
                         workflow_save: qsTr("a workflow") })
        return qsTr("Approval · %1").arg(names[action] || action)
    }
    // Its checks (GitHub check runs and statuses, GitLab's pipeline) on the latest commit.
    function checksLook(checks) {
        return ({ passing: { text: qsTr("Checks passing"), icon: "circle-check", tint: ok },
                  failing: { text: qsTr("Checks failing"), icon: "circle-x", tint: bad },
                  pending: { text: qsTr("Checks running"), icon: "loader", tint: warn },
                  none: { text: qsTr("No checks"), icon: "circle-dashed", tint: muted } })[checks]
            || { text: qsTr("Checks unknown"), icon: "circle-help", tint: muted }
    }

    // A project's stage agents (switchboard-core: internal/core/stages.go): a consult's role, or "".
    function stageName(stage) {
        return ({ planner: qsTr("Planner"), tester: qsTr("Tester"), reviewer: qsTr("Reviewer") })[stage] || ""
    }
    // How a stage stands on a request.
    function stageLook(state) {
        return ({ passed: { icon: "circle-check", tint: ok }, not_needed: { icon: "minus", tint: muted }, skipped: { icon: "minus", tint: muted },
                  running: { icon: "loader", tint: warn }, unread: { icon: "circle-dashed", tint: warn }, waiting: { icon: "clock", tint: muted },
                  stale: { icon: "circle-alert", tint: warn }, blocked: { icon: "ban", tint: bad } })[state]
            || { icon: "circle-x", tint: bad }
    }

    // a past moment: its time today, else its day too
    function moment(ms, now) {
        const d = new Date(ms), t = Qt.formatTime(d, "HH:mm")
        return d.toDateString() === new Date(now).toDateString() ? t : Qt.locale().toString(d, "d MMM") + " " + t
    }
    // Work cards (switchboard-core: client-contract.md, "Work cards"): a card's state as an icon,
    // what is new in it, and how a check of it stands.
    // read: in Earlier, or kept in New results by its open request
    function workSeen(card) { return card.group === "earlier" || card.group === "new" && !card.new }
    function workGlyph(card) {
        if (card.group === "needs") return { icon: "circle-alert", tint: bad }
        if (card.error || card.new_kind === "checks_failing" || card.new_kind === "stopped") return { icon: "circle-x", tint: bad }
        const prs = card.pulls || []
        if (prs.length > 0 && prs.every(p => p.state === "merged")) return { icon: "git-merge", tint: agent }
        if ((card.checked_by || []).some(s => s.state === "failed")) return { icon: "circle-x", tint: bad }
        return { icon: "circle-check", tint: workSeen(card) ? muted : ok }
    }
    function workLine(card) { return card.group === "working" && card.steps && card.steps.now ? card.steps.now : card.outcome || (workSeen(card) && card.status === "stopped" ? qsTr("Stopped") : "") }
    function workNew(kind) {
        return ({ question: qsTr("New question"), approval: qsTr("New approval"), report: qsTr("New result"), checks_failing: qsTr("Checks failing"), check: qsTr("New check"),
                  pull_ready: qsTr("Ready"), pull_merged: qsTr("Merged"), stopped: qsTr("Stopped"), proof: qsTr("New proof") })[kind] || qsTr("New")
    }
    function workStage(state) {
        return ({ passed: qsTr("passed"), failed: qsTr("failed"), running: qsTr("running"), blocked: qsTr("blocked"), missing: qsTr("not run yet"), waiting: qsTr("waiting"),
                  stale: qsTr("needs another run"), unread: qsTr("passed, not read yet"), reported: qsTr("reported"), not_needed: qsTr("not needed"), skipped: qsTr("skipped") })[state] || state
    }

    function workStageLook(state) {
        return state === "reported" ? { icon: "circle-check", tint: muted } : state === "missing" ? { icon: "circle-dashed", tint: muted } : stageLook(state)
    }
    function workNewsLook(n) {
        return ({ question: { icon: "circle-help", tint: bad }, approval: { icon: "shield-check", tint: warn }, stopped: { icon: "circle-x", tint: bad },
                  checks_failing: { icon: "circle-x", tint: bad }, report: { icon: "circle-check", tint: ok }, pull_ready: { icon: "git-merge", tint: ok },
                  pull_merged: { icon: "git-merge", tint: agent }, pull_closed: { icon: "git-pull-request-closed", tint: bad }, pull_opened: { icon: "git-pull-request", tint: muted },
                  proof: { icon: n.state === "video" ? "film" : n.state === "application" ? "file-text" : "image", tint: accent }, artifact: { icon: "file-text", tint: accent },
                  check: n.state === "pass" ? { icon: "circle-check", tint: ok } : n.state === "fail" ? { icon: "circle-x", tint: bad } : { icon: "circle-check", tint: muted } })[n.kind]
            || { icon: "circle", tint: muted }
    }

    // A model provider's kind as an icon (Settings → Models, the mention picker).
    function providerIcon(kind) {
        return ({ anthropic: "sparkles", "claude-subscription": "sparkles", openai: "bot", "chatgpt-plan": "bot", google: "shapes", openrouter: "route" })[kind] || "server"
    }
    // (modelnames.h, isSubscription)
    function isSubscription(kind) { return kind === "claude-subscription" || kind === "chatgpt-plan" }
    // Reasoning effort levels, lowest first (a model's caps.efforts is a subset), and their names.
    readonly property var effortLevels: ["minimal", "low", "medium", "high", "xhigh", "max"]
    function effortName(level) {
        return ({ minimal: qsTr("Minimal"), low: qsTr("Low"), medium: qsTr("Medium"), high: qsTr("High"),
                  xhigh: qsTr("Extra high"), max: qsTr("Max") })[level] || level
    }
    // How many of EffortMeter's five bars a level fills ("": none).
    function effortBars(level) {
        return ({ minimal: 1, low: 1, medium: 2, high: 3, xhigh: 4, max: 5 })[level] || 0
    }
    // What Default means for a chat: "the project's: High", else "the model's own".
    function effortDefaultHint(projectLevel) {
        return projectLevel ? qsTr("project's: %1").arg(effortName(projectLevel)) : qsTr("the model's own")
    }
    // Models Operator can run on: they passed the tool-call test. A subscription's
    // only run inside an agent's container.
    readonly property var operatorModels: backend.models.filter(m => m.tested && !m.untested
        && (m.caps || {}).tools !== false && !/embed/i.test(m.name)
        && !isSubscription((backend.providers.find(p => p.id === m.provider_id) || {}).kind))
    // what a model's provider is, and where ("Anthropic · api.anthropic.com")
    function providerOf(modelId) {
        const m = backend.models.find(x => x.id === modelId)
        const p = m ? backend.providers.find(x => x.id === m.provider_id) : null
        if (!p)
            return ""
        const hosts = { anthropic: "api.anthropic.com", openai: "api.openai.com", google: "generativelanguage.googleapis.com", openrouter: "openrouter.ai" }
        // (the address's host: after the scheme, before a path; no user part)
        const addr = /^[a-z][a-z0-9+.-]*:\/\/(?:[^@\/?#]*@)?([^\/?#]+)/i.exec(p.base_url || "")
        const host = (addr ? addr[1] : "") || hosts[p.kind] || ""
        return host ? qsTr("%1 · %2").arg(p.name || p.kind).arg(host) : (p.name || p.kind || "")
    }
    // The window's shortcuts (Main.qml binds these strings; the cheat sheet and the palettes
    // name them): only these, no others (the cheat sheet lists them)
    readonly property var keys: ({
        dashboard: "Ctrl+D", operator: "Ctrl+O", automations: "Ctrl+A", switcher: "Ctrl+E",
        machines: "Ctrl+M", settings: "Ctrl+,", actions: "Ctrl+P", help: "Ctrl+?"
    })
}
