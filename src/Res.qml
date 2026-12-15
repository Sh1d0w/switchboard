pragma Singleton
import QtQuick

// Chat resources' words (switchboard-core: docs/site/reference/client-contract.md, "Chat
// resources"): what runs beside the chats, today a chat's Docker VM. Every list, the chip, the
// card and the settings say a resource the same way through these; they read the kind only for
// its name and icon, so a later kind (an Android device, the browser) needs only its words here. The Android
// app says the same (its ResourceWords.kt). A binding that calls one of these which reads the
// backend names what it reads itself ((backend.resources, Res.machineLine(m))): reads made in
// here aren't tracked for it.
QtObject {
    // ---- the kind ----
    function kindRank(kind) { return kind === "docker" ? 0 : kind === "android" ? 1 : kind === "browser" ? 2 : 3 }
    function kindName(kind) { return kind === "docker" ? qsTr("Docker") : kind === "android" ? qsTr("Android device") : kind === "browser" ? qsTr("Browser") : (kind || "") }
    function kindWord(kind) { return kind === "docker" ? qsTr("Docker") : kind === "android" ? qsTr("Device") : kind === "browser" ? qsTr("Browser") : (kind || "") }
    function kindIcon(kind) { return kind === "docker" ? "container" : kind === "android" ? "smartphone" : kind === "browser" ? "app-window" : "box" }
    // the kinds with a live screen (Watch on a running one: DeviceViewer, by kind)
    function watchable(kind) { return kind === "android" || kind === "browser" }
    // the distinct kinds of a list, in kind order
    function kinds(list) {
        const out = []
        for (const r of list) if (out.indexOf(r.kind) < 0) out.push(r.kind)
        return out.sort((a, b) => kindRank(a) - kindRank(b) || (a < b ? -1 : a > b ? 1 : 0))
    }
    // "Docker", "Docker + device", "Docker + 2" (three kinds: the first and how many more)
    function kindsWord(ks) {
        if (ks.length === 0) return ""
        if (ks.length === 1) return kindWord(ks[0])
        if (ks.length > 2) return qsTr("%1 + %2").arg(kindWord(ks[0])).arg(ks.length - 1)
        return qsTr("%1 + %2").arg(kindWord(ks[0])).arg(kindWord(ks[1]).toLowerCase())
    }

    // ---- states ----
    readonly property var shownStates: ["preparing", "starting", "running", "stopping", "failed"]
    function shown(r) { return shownStates.indexOf(r.state) >= 0 }      // the chip's rule: anything but stopped
    function live(r) { return r.state === "running" || r.state === "starting" || r.state === "preparing" } // what Stop applies to (a start still preparing ends at once)
    function busy(r) { return r.state === "preparing" || r.state === "starting" }
    // the worst first (failed, preparing, starting, running, stopping, stopped), then the most memory
    function stateRank(s) { return ({ failed: 0, preparing: 1, starting: 2, running: 3, stopping: 4, stopped: 5 })[s] ?? 6 }
    function byWorst(a, b) {
        return stateRank(a.state) - stateRank(b.state) || memUsed(b) - memUsed(a)
            || (b.stopped_at || 0) - (a.stopped_at || 0) || (a.id < b.id ? -1 : a.id > b.id ? 1 : 0)
    }
    function memUsed(r) { return r.memory && live(r) ? Number(r.memory.used || 0) : 0 }

    // ---- numbers ----
    function bytes(n) {
        n = Number(n || 0)
        const units = ["B", "KB", "MB", "GB", "TB", "PB"]
        let i = 0
        while (n >= 1024 && i < units.length - 1) { n /= 1024; i++ }
        return n.toLocaleString(Qt.locale(), 'f', i === 0 || n >= 10 ? 0 : 1) + " " + units[i]
    }
    // "2.1 of 12 GB" (one unit when both share it), else "512 MB of 12 GB"
    function bytesOf(used, limit) {
        const u = bytes(used), l = bytes(limit)
        const uu = u.split(" ")[1], lu = l.split(" ")[1]
        return uu === lu ? qsTr("%1 of %2").arg(u.split(" ")[0]).arg(l) : qsTr("%1 of %2").arg(u).arg(l)
    }
    function ago(ms) { // ms: how long ago
        const s = Math.max(0, ms / 1000)
        if (s < 60) return qsTr("just now")
        if (s < 3600) return qsTr("%1 min ago").arg(Math.floor(s / 60))
        if (s < 86400) return qsTr("%1 h ago").arg(Math.floor(s / 3600))
        return qsTr("%1 d ago").arg(Math.floor(s / 86400))
    }
    function cap(t) { return t ? t.charAt(0).toUpperCase() + t.slice(1) : "" }

    // ---- a row's lines (serverNow: the server's clock now) ----
    // line 1, the state words: "Running · 12:41"
    function stateWords(r, serverNow, kept) {
        let w
        switch (r.state) {
        case "preparing": w = qsTr("Getting ready"); break
        case "starting": w = r.started_at ? qsTr("Starting · %1").arg(Ui.clock(serverNow - r.started_at)) : qsTr("Starting"); break
        case "running": w = r.started_at ? qsTr("Running · %1").arg(Ui.clock(serverNow - r.started_at)) : qsTr("Running"); break
        case "stopping": w = qsTr("Stopping"); break
        case "stopped": {
            // (the user's own Stop of a browser holds: the agent's next request doesn't start it)
            const mine = r.kind === "browser" && r.detail && r.detail.held
            const word = mine ? qsTr("Stopped by you") : qsTr("Stopped")
            w = kept && r.disk && r.disk.own > 0 ? qsTr("%1 · %2 kept").arg(word).arg(bytes(r.disk.own)) : word
            break
        }
        case "failed": w = qsTr("Couldn't start"); break
        default: w = r.state || ""
        }
        return r.stale ? qsTr("%1 · not reporting").arg(w) : w
    }
    // line 2, what it is and holds: [{text, warn}] joined " · " ([] when it doesn't run)
    function holdParts(r) {
        if (!(r.state === "running" || r.state === "starting" || r.state === "stopping")) return []
        const out = []
        const d = r.detail || {}
        if (r.kind === "docker") {
            const n = Number(d.containers || 0)
            out.push({ text: n === 0 ? qsTr("no containers") : n === 1 ? qsTr("1 container") : qsTr("%1 containers").arg(n), warn: false })
            const ports = portsWord(d.ports)
            if (ports) out.push({ text: ports, warn: false })
            if (d.tier === "compose") { out.unshift({ text: qsTr("Docker (no VM)"), warn: false }); return out } // (a rootless engine: no VM, no limit of its own)
        }
        if (r.kind === "android") {
            const what = deviceWhat(d)
            if (what) out.push({ text: what, warn: false })
        }
        if (r.kind === "browser") {
            const what = browserWhat(d)
            if (what) out.push({ text: what, warn: false })
        }
        if (r.memory && Number(r.memory.limit || 0) > 0) {
            const full = Number(r.memory.used || 0) > 0.9 * Number(r.memory.limit)
            out.push({ text: bytesOf(r.memory.used || 0, r.memory.limit) + (full ? qsTr(" · nearly full") : ""), warn: full })
        }
        if (Number(r.cpus || 0) > 0) out.push({ text: r.cpus === 1 ? qsTr("1 CPU") : qsTr("%1 CPUs").arg(r.cpus), warn: false })
        return out
    }
    // the ports its containers publish, reachable in the chat at localhost: "Ports 8080, 5432" (4 at most, then "+N")
    function portsWord(ports) {
        const p = (ports || []).filter(x => Number(x) > 0)
        if (p.length === 0) return ""
        return qsTr("Ports %1").arg(p.slice(0, 4).join(", ")) + (p.length > 4 ? qsTr(" +%1").arg(p.length - 4) : "")
    }
    // a machine's shared item, by its kind
    function sharedName(kind, api) {
        return kind === "docker-image" ? qsTr("VM image") : kind === "docker-cache" ? qsTr("Image cache")
             : kind === "android-emulator" ? qsTr("Android emulator")
             : kind === "android-system" ? (api ? versionName(api) : qsTr("Android system image"))
             : kind === "browser-root" ? qsTr("Browser root") : kind
    }

    // ---- the browser (switchboard-core: docs/site/reference/client-contract.md, "Agents' browser") ----
    // "Chrome 159": the major version of its Chrome ("159.0.8154.59"; "Chrome" before one is known)
    function chromeWord(v) {
        const major = String(v || "").split(".")[0]
        return /^\d+$/.test(major) ? qsTr("Chrome %1").arg(major) : qsTr("Chrome")
    }
    // the shapes' words; "" or an unknown one reads as its size (a project's "" is resolved by the server)
    function shapeName(id) { return id === "desktop" ? qsTr("Desktop") : id === "laptop" ? qsTr("Laptop") : id === "tablet" ? qsTr("Tablet") : "" }
    // "Desktop · 1280×800 · WebGL": its shape, its pages' viewport and software WebGL when on
    function browserWhat(d) {
        d = d || {}
        const parts = []
        const name = shapeName(d.shape)
        if (name) parts.push(name)
        if (Number(d.width || 0) > 0 && Number(d.height || 0) > 0) parts.push(qsTr("%1×%2").arg(d.width).arg(d.height))
        if (d.webgl) parts.push(qsTr("WebGL"))
        return parts.join(" · ")
    }
    // a browser's preparation step, named (`root`: the machine builds its root once; `chrome`: Chrome's download)
    function browserStep(step) {
        switch (step) {
        case "root": return qsTr("Browser root (once per machine)")
        case "chrome": return qsTr("Chrome download")
        case "start": return qsTr("Starting the browser")
        }
        return step
    }
    function browserCap(c) { return kindCap(c, "browser") }
    // ---- the browser's action log (an `A` record's fields; client-contract.md, "The browser's live view") ----
    // Its strings are the page's words: drawn as plain text only, never as rich text or links.
    function actionIcon(kind) {
        return ({ navigate: "globe", click: "mouse-pointer-click", type: "text-cursor", key: "keyboard", scroll: "arrow-up-down",
                  script: "code", shot: "camera", tab: "app-window", dialog: "message-square", download: "download",
                  blocked: "ban", more: "ellipsis" })[kind] || "circle-dot"
    }
    // "navigated to http://localhost:3000/checkout", "clicked 'Sign in'", "typed 12 characters into #email";
    // a viewer's own (by user): "you clicked 'Sign in'"; an unknown kind: its text as it is
    // An action log line's words. The server's `text` is the whole line ("clicked 'Sign in'",
    // "typed 12 characters into #email", "3 scripts run": switchboard-core:
    // internal/chatweb/view.go); one that reads as only the label, key or host (the contract's
    // wording) is put in a line of the kind's own.
    readonly property var actionLeads: ({
        navigate: ["went to", "navigated", "opened"], click: ["clicked", "double-clicked", "right-clicked", "tapped"], type: ["typed"],
        key: ["pressed"], scroll: ["scrolled"], script: ["ran"], shot: ["took"], tab: ["opened", "closed", "switched", "a tab"],
        dialog: ["the page"], download: ["started", "downloaded"], blocked: ["blocked"]
    })
    function actionWords(kind, by, text, url) {
        text = String(text || ""); url = String(url || "")
        const leads = actionLeads[kind]
        let w
        if (text && (!leads || /^\d/.test(text) || leads.some(l => text === l || text.startsWith(l + " ") || text.startsWith(l + ":"))))
            w = text // (the server's line, or an unknown kind's text: as it is)
        else switch (kind) {
        case "navigate": w = qsTr("went to %1").arg(url || text); break
        case "click": w = text ? qsTr("clicked '%1'").arg(text) : qsTr("clicked"); break
        case "type": w = text ? qsTr("typed into %1").arg(text) : qsTr("typed"); break
        case "key": w = text ? qsTr("pressed %1").arg(text) : qsTr("pressed a key"); break
        case "scroll": w = text ? qsTr("scrolled %1").arg(text) : qsTr("scrolled"); break
        case "script": w = text ? qsTr("ran a script: %1").arg(text) : qsTr("ran a script"); break
        case "shot": w = qsTr("took a screenshot"); break
        case "tab": w = text ? qsTr("tab: %1").arg(text) : qsTr("switched tabs"); break
        case "dialog": w = text ? qsTr("the page said: %1").arg(text) : qsTr("the page showed a dialog"); break
        case "download": w = text ? qsTr("started a download: %1").arg(text) : qsTr("started a download"); break
        case "blocked": w = text ? qsTr("blocked %1").arg(text) : qsTr("blocked a host"); break
        case "more": w = qsTr("…and more"); break
        default: w = url || String(kind || "")
        }
        return by === "user" && !/^you\b/.test(w) ? qsTr("you %1").arg(w) : w
    }
    // the how-to's part about what a machine needs (when the server's capability carries no `docs`)
    readonly property string browserDocs: "https://github.com/Sh1d0w/switchboard-core/blob/main/docs/site/how-to/browser-for-agents.md#what-a-machine-needs"
    // shown first, before Set up, where Set up can load Switchboard's AppArmor profile (`fix` apparmor)
    readonly property string apparmorNote: qsTr("Set up adds an AppArmor profile, switchboard-browser, which lets Switchboard's browser units (and any local program that asks for it by name) use user namespaces, as Ubuntu's own profiles for browsers do.")
    // a machine on an older Switchboard has no `browser` capability
    readonly property string browserUpdateLine: qsTr("Update this machine to give its agents a browser")
    // the machines whose "Browser can't start here" card was closed (until the app restarts)
    property var browserCantClosed: ({})

    // ---- Android devices (switchboard-core: docs/site/reference/client-contract.md, "Android devices") ----
    // the shapes' words (the server's names for its profiles are longer: "Phone, full HD")
    function profileName(id) {
        return id === "phone" ? qsTr("Phone") : id === "phone_hd" ? qsTr("Phone HD") : id === "tablet" ? qsTr("Tablet") : (id || "")
    }
    // "Android 15 (API 35)", from the server's offered versions when it named them
    property var versionNames: ({ 34: "Android 14", 35: "Android 15", 36: "Android 16" })
    function versionName(api, name) {
        const n = name || versionNames[api] || ""
        return n ? qsTr("%1 (API %2)").arg(n).arg(api) : qsTr("Android API %1").arg(api)
    }
    // "Android 15 · Phone", a device's version and shape (from its detail; "" before it has one)
    function deviceTitle(d) {
        d = d || {}
        const v = d.name || (d.api ? (versionNames[d.api] || qsTr("API %1").arg(d.api)) : "")
        return [v, profileName(d.profile)].filter(x => x).join(" · ")
    }
    // the device's row title: "Android 15 · Phone", or "Android device" before its detail is known
    function deviceRowTitle(r) { const t = deviceTitle(r.detail); return t || kindName("android") }
    // "API 35 · Phone · 720×1600": what a running device is
    function deviceWhat(d) {
        d = d || {}
        const parts = []
        if (d.api) parts.push(qsTr("API %1").arg(d.api))
        if (d.profile) parts.push(profileName(d.profile))
        if (Number(d.width || 0) > 0 && Number(d.height || 0) > 0) parts.push(qsTr("%1×%2").arg(d.width).arg(d.height))
        return parts.join(" · ")
    }
    // "2 watching" (its screen, now; "" when nobody does)
    function watchingWord(n) { n = Number(n || 0); return n <= 0 ? "" : qsTr("%1 watching").arg(n) }
    function viewersOf(r) { return r && watchable(r.kind) && r.detail ? Number(r.detail.viewers || 0) : 0 }
    // a device's preparation step, named
    function deviceStep(step, d) {
        switch (step) {
        case "emulator": return qsTr("Android emulator")
        case "image": return d && d.api ? versionName(d.api, d.name) : qsTr("Android system image")
        case "base": return qsTr("First boot (once)")
        case "start": return qsTr("Starting the device")
        }
        return step
    }
    // a kind's capability, whatever shape it comes in: nested by kind ({android: {tier…}}, as on a
    // machine) or the kind's own ({tier…}, as a setup line's)
    function kindCap(c, kind) {
        if (!c) return ({})
        if (c[kind]) return c[kind]
        return c.tier !== undefined ? c : ({})
    }
    function androidCap(c) { return kindCap(c, "android") }
    // why a machine can't run devices, with the packages it lacks: "the Android emulator needs libpulse0, libxi6"
    function androidCantLine(cap) {
        let t = cap.reason || qsTr("not supported")
        if ((cap.packages || []).length > 0 && t.indexOf(cap.packages[0]) < 0) t = qsTr("%1 (missing: %2)").arg(t).arg(cap.packages.join(", "))
        return t
    }
    // the copyable command that installs the missing host packages (Debian and Ubuntu; switchboard-core:
    // docs/site/how-to/android-devices.md, "What a machine needs")
    // the how-to's part about a machine that can't run devices (the contract: the packages are shown
    // "with the docs link"; the server's capability carries none for Android, so the app has it)
    readonly property string androidDocs: "https://github.com/Sh1d0w/switchboard-core/blob/main/docs/site/how-to/android-devices.md#what-a-machine-needs"
    function androidPackagesCommand(cap) {
        const p = cap && cap.fix === "packages" ? (cap.packages || []) : []
        return p.length > 0 ? "sudo apt install --no-install-recommends " + p.join(" ") : ""
    }
    // Remove on a machine's Android item asks with what goes with it (switchboard-core:
    // client-contract.md, "Android devices": stopped devices on a version are freed with it, and
    // the emulator takes every version): `disks` is how many chats' devices build on the version.
    function sharedRemoveConfirm(it) {
        if (it.kind === "android-emulator") return qsTr("Remove? Every version and its devices go too")
        const d = Number(it.disks || 0)
        if (d === 1) return qsTr("Remove? 1 chat's device goes too")
        if (d > 1) return qsTr("Remove? %1 chats' devices go too").arg(d)
        return Number(it.disk || 0) > 0 ? qsTr("Remove %1? Downloaded again if needed").arg(bytes(it.disk)) : qsTr("Remove? Downloaded again if needed")
    }
    // The live screen's end, from E's `reason` and `by`, the server's own words (switchboard-core:
    // client-contract.md, "The live screen"). A device's stop (`by` idle, user, agent, chat or
    // machine) comes with a bare reason ("no adb use for 20 min"): "The device stopped: no adb use
    // for 20 min". Any other end is said as it comes ("4 are watching already", "can't read the
    // device's screen", a later server's new one): never "The device stopped: 4 are watching already".
    // (a sentence, with its full stop, as the viewer's other notices; Android's DeviceWords.endWords)
    // The browser's (kind `browser`) says "The browser stopped" the same way.
    function screenEndWords(reason, by, kind) {
        const stop = ["idle", "user", "agent", "chat", "machine"].indexOf(by || "") >= 0
        const r = String(reason || "").trim().replace(/\.+$/, "")
        const b = kind === "browser"
        if (r === "") return stop ? (b ? qsTr("The browser stopped.") : qsTr("The device stopped.")) : qsTr("The screen's stream ended.")
        const said = b ? "the browser stopped" : "the device stopped"
        if (stop && r.toLowerCase().indexOf(said) !== 0) return (b ? qsTr("The browser stopped: %1.") : qsTr("The device stopped: %1.")).arg(r)
        return cap(r) + "."
    }
    function holdLine(r) { return holdParts(r).map(p => p.text).join(" · ") }
    // line 3, its disk: "Disk 1.4 GB · shares 3.2 GB"
    function diskLine(r) {
        if (r.state === "preparing" || !r.disk) return ""
        const own = Number(r.disk.own || 0), shared = Number(r.disk.shared || 0)
        if (own <= 0 && shared <= 0) return ""
        return shared > 0 ? qsTr("Disk %1 · shares %2").arg(bytes(own)).arg(bytes(shared)) : qsTr("Disk %1").arg(bytes(own))
    }
    function diskTip(r) {
        if (!r.disk) return ""
        const own = qsTr("%1 is this chat's own and is freed with it.").arg(bytes(r.disk.own || 0))
        return Number(r.disk.shared || 0) > 0
            ? own + " " + qsTr("%1 is shared with other chats on %2, counted once.").arg(bytes(r.disk.shared)).arg(r.machine || qsTr("its machine"))
            : own
    }
    // line 4, when it stops, or why it stopped or failed
    function stopLine(r, serverNow) {
        if (r.state === "running" || r.state === "starting") {
            const s = r.stops
            if (!s || !s.text) return ""
            if (s.at && s.at - serverNow < 600000) {
                const m = /^after \d+ min(utes)? (.*)$/.exec(s.text)
                const left = Ui.clock(Math.max(0, s.at - serverNow))
                return m ? qsTr("Stops in %1 %2").arg(left).arg(m[2]) : qsTr("Stops in %1").arg(left)
            }
            return qsTr("Stops %1").arg(s.text)
        }
        if (r.state === "stopped") {
            const why = r.reason || ({ idle: qsTr("not used for a while"), user: qsTr("you stopped it"), agent: qsTr("the agent stopped it"),
                                      chat: qsTr("the chat stopped"), machine: qsTr("the machine stopped it"), error: qsTr("an error") })[r.by] || ""
            let t = r.stopped_at ? qsTr("Stopped %1").arg(ago(serverNow - r.stopped_at)) : qsTr("Stopped")
            if (why) t = qsTr("%1: %2").arg(t).arg(why)
            if (r.disk && r.disk.own > 0) t = qsTr("%1. Disk kept: %2").arg(t).arg(bytes(r.disk.own))
            return t
        }
        if (r.state === "failed") return cap(r.reason || qsTr("it couldn't start"))
        return ""
    }
    // a preparing row's line: "Building the VM image · 1.1 of 1.7 GB · 0:48"
    function prepLine(r, localNow) {
        const p = r.progress || {}
        let t = p.text || qsTr("Getting ready")
        if (p.unit === "bytes" && Number(p.total || 0) > 0) t = qsTr("%1 · %2").arg(t).arg(bytesOf(p.done || 0, p.total))
        const since = backend.resourcePreparingSince(r.id)
        if (since > 0) t = qsTr("%1 · %2").arg(t).arg(Ui.clock(localNow - since))
        return t
    }
    function prepShare(r) { const p = r.progress || {}; return Number(p.total || 0) > 0 ? Math.min(1, Number(p.done || 0) / Number(p.total)) : -1 }

    // ---- the buttons' words ----
    function stopConfirm(r) {
        if (r.state === "preparing") return qsTr("Stop? It won't start") // (the machine's image build goes on for the others)
        return r.kind === "docker" ? qsTr("Stop? Its containers stop") : r.kind === "android" ? qsTr("Stop? The app's state stays")
             : r.kind === "browser" ? qsTr("Stop? Its profile stays") : qsTr("Stop?")
    }
    function stopTip(r) {
        return r.kind === "docker" ? qsTr("Docker starts again if the agent uses it.")
             : r.kind === "android" ? qsTr("The device starts again only when the agent asks for it.")
             : r.kind === "browser" ? qsTr("It stays stopped until the agent starts it on purpose, or you start it here.") : ""
    }
    function freeConfirm(r) {
        const own = r.disk ? Number(r.disk.own || 0) : 0
        if (own <= 0) return qsTr("Free disk?")
        return r.kind === "docker" ? qsTr("Free %1? Images download again").arg(bytes(own))
             : r.kind === "android" ? qsTr("Free %1? Installed apps go").arg(bytes(own))
             : r.kind === "browser" ? qsTr("Free %1? Sign-ins and downloads go").arg(bytes(own))
             : qsTr("Free %1?").arg(bytes(own))
    }
    // Set up again, only when the cause is the machine's (its image failed to be prepared, or it
    // can't run the kind): an out-of-memory or a crash isn't (the server has no cause field)
    function machineCause(r) {
        if (r.state !== "failed") return false
        const api = r.kind === "android" && r.detail ? Number(r.detail.api || 0) : 0
        for (const s of backend.resourceShared)
            if (s.machine_id === r.machine_id && s.state === "failed"
                && (s.kind === r.kind + "-image" || (r.kind === "browser" && s.kind === "browser-root")
                    || (r.kind === "android" && (s.kind === "android-emulator" || (s.kind === "android-system" && (!api || s.api === api))))))
                return true
        for (const m of backend.machines)
            if (m.id === r.machine_id && capOf(m.capability, r.kind).tier === "none") return true
        return false
    }

    // ---- several ----
    // "Running beside this chat: Docker (3 containers, 2.1 GB)"
    function chipTip(list, tree) {
        const parts = list.map(r => {
            let what
            if (r.state === "failed") what = qsTr("couldn't start")
            else if (r.state === "preparing") what = qsTr("getting ready")
            else if (r.state === "starting") what = qsTr("starting")
            else if (r.state === "stopping") what = qsTr("stopping")
            else {
                const bits = []
                if (r.kind === "docker" && r.detail) {
                    const n = Number(r.detail.containers || 0)
                    bits.push(n === 1 ? qsTr("1 container") : qsTr("%1 containers").arg(n))
                }
                if (r.kind === "android" && r.detail) {
                    const t = deviceTitle(r.detail)
                    if (t) bits.push(t)
                    const w = watchingWord(r.detail.viewers)
                    if (w) bits.push(w)
                }
                if (r.kind === "browser" && r.detail) {
                    bits.push(chromeWord(r.detail.chrome))
                    const w = watchingWord(r.detail.viewers)
                    if (w) bits.push(w)
                }
                if (r.memory && r.memory.used > 0) bits.push(bytes(r.memory.used))
                what = bits.join(", ")
            }
            const name = tree ? qsTr("%1 for %2").arg(kindName(r.kind)).arg(backend.chatTitle(r.thread_id) || qsTr("an agent")) : kindName(r.kind)
            return what ? qsTr("%1 (%2)").arg(name).arg(what) : name
        })
        return (tree ? qsTr("Running beside this chat's agents: %1") : qsTr("Running beside this chat: %1")).arg(parts.join(", "))
    }
    // "5.3 GB · 2.9 GB disk": the running ones' memory, and the own disks
    function totalsLine(list) {
        let mem = 0, disk = 0
        for (const r of list) { mem += memUsed(r); disk += r.disk ? Number(r.disk.own || 0) : 0 }
        const out = []
        if (mem > 0) out.push(bytes(mem))
        if (disk > 0) out.push(qsTr("%1 disk").arg(bytes(disk)))
        return out.join(" · ")
    }
    // "2 Docker · 1 device": the not stopped, per kind
    function countsLine(list) {
        const n = {}
        for (const r of list) if (r.state !== "stopped") n[r.kind] = (n[r.kind] || 0) + 1
        return kinds(list.filter(r => r.state !== "stopped")).map(k => k === "docker" ? qsTr("%1 Docker").arg(n[k])
                                                                 : k === "android" ? (n[k] === 1 ? qsTr("1 device") : qsTr("%1 devices").arg(n[k]))
                                                                 : k === "browser" ? (n[k] === 1 ? qsTr("1 browser") : qsTr("%1 browsers").arg(n[k]))
                                                                 : qsTr("%1 %2").arg(n[k]).arg(k)).join(" · ")
    }
    // what runs on a machine, for its row: "2 Docker · 9.4 GB" ("" when nothing runs)
    function machineLine(m) {
        const known = backend.machineResources(m.id)
        const list = known.filter(r => r.state !== "stopped")
        let mem = 0
        for (const r of list) mem += memUsed(r)
        if (list.length > 0) return [countsLine(list), mem > 0 ? bytes(mem) : ""].filter(s => s).join(" · ")
        if (known.length > 0) return "" // (the store follows its events: the machine's own totals are as of its last reading, before a Stop)
        const t = m.resources || {}
        if (Number(t.running || 0) > 0)
            return [qsTr("%1 running").arg(t.running), Number(t.memory_used || 0) > 0 ? bytes(t.memory_used) : ""].filter(s => s).join(" · ")
        return ""
    }
    // the kind icons of a chat's summary ([{kind, state}]): what its agent card shows
    function summaryTip(sum) {
        const names = kinds(sum || []).map(k => kindName(k))
        if (names.length === 0) return ""
        return qsTr("Runs %1").arg(names.length === 1 ? names[0] : names.slice(0, -1).join(", ") + qsTr(" and ") + names[names.length - 1])
    }
    function summaryTint(sum) {
        const s = sum || []
        return s.some(x => x.state === "failed") ? Ui.warn : s.some(x => x.state === "preparing" || x.state === "starting") ? Ui.accent : Ui.muted
    }

    // a machine's Docker (`docker` on GET /machines, `docker_host` on its usage: switchboard-core:
    // docs/site/reference/client-contract.md, Machines): "Docker 29.10.2 · Docker CE · live-restore on"
    // ("" when it hasn't been read: an older machine, or one that hasn't said hello)
    function dockerHostLine(d) {
        if (!d || !d.version) return ""
        const parts = [qsTr("Docker %1").arg(d.version)]
        if (d.source === "ce") parts.push(qsTr("Docker CE"))
        else if (d.source === "distro") parts.push(d.package ? qsTr("the distribution's (%1)").arg(d.package) : qsTr("the distribution's"))
        else if (d.source === "other") parts.push(qsTr("its own install"))
        if (d.rootless) parts.push(qsTr("rootless"))
        else parts.push(d.live_restore ? qsTr("live-restore on") : qsTr("live-restore off"))
        return parts.join(" · ")
    }
    // what Set up again would fix there: [{text, command?, docs?}], the text as it is (a plain
    // string read as its text)
    function dockerNotices(d) {
        if (!d || !d.notices || d.notices.length === 0) return []
        return Array.from(d.notices).map(n => typeof n === "string" ? { text: n } : n).filter(n => n && n.text)
    }

    // a kind's capability from a machine's (or a setup line's) `capability`: {docker: {tier, reason?,
    // fix?, docs?, command?, offer?}}, the same shape everywhere ({} when absent: an older machine).
    // A tier this app doesn't know reads as none (the contract's rule: it can't say what runs there):
    // each kind's own (Docker's vm and compose, a device's device, the browser's browser).
    readonly property var tiers: ({ docker: ["vm", "compose", "none"], android: ["device", "none"], browser: ["browser", "none"] })
    function capOf(c, kind) {
        kind = kind || "docker"
        const k = c && c[kind]
        if (!k || typeof k !== "object") return ({})
        const known = tiers[kind] || ["none"]
        return known.indexOf(k.tier) >= 0 ? k : Object.assign({}, k, { tier: "none" })
    }
    function dockerCap(c) { return capOf(c, "docker") }
}
