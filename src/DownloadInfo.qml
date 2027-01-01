import QtQuick

// One download's state for what shows it (src/downloads.h), and its words. While this is visible
// its row counts as seen: a download that ends then says so there, not in a toast.
Item {
    id: di
    property string kind: "File"
    property var file: ({}) // {sha, name, size, mime}
    property var info: ({ phase: "" })
    readonly property string sha: String(file && file.sha || "")
    readonly property string key: kind + ":" + sha
    readonly property string phase: info.phase || ""
    readonly property bool active: phase === "running" || phase === "waiting"
    readonly property bool showing: active && info.opened
    readonly property real fraction: info.total > 0 ? Math.max(0, Math.min(1, info.received / info.total)) : 0
    readonly property string again: info.received > 0 ? qsTr("Resume") : qsTr("Try again")
    readonly property string sizes: active || !(info.received > 0) ? (info.total > 0 ? Ui.sizeOf(info.received, info.total) : info.received > 0 ? Ui.fileSize(info.received) : "")
                                                                    : qsTr("%1 kept").arg(info.total > 0 ? Ui.sizeOf(info.received, info.total) : Ui.fileSize(info.received))
    readonly property string status: {
        switch (phase) {
        case "running":
            if (info.saving) return qsTr("Saving to Downloads")
            if (!info.started) return qsTr("Starting the download")
            return info.left >= 0 && info.perSecond > 0 && info.perSecond < 100 * 1024 ? qsTr("Downloading, slow connection") : qsTr("Downloading")
        case "waiting": return qsTr("Waiting for the connection")
        case "stopped": return qsTr("Stopped")
        case "failed": return info.why
        case "done": return Ui.fileSize(info.total) + (info.saved ? qsTr(", in Downloads") : qsTr(", on this computer"))
        }
        return ""
    }
    readonly property string timeLeft: !(info.left >= 0) ? "" : info.left < 60 ? qsTr("under 1 min left") : Ui.timeLeft(info.left)
    readonly property string pace: phase === "waiting" ? qsTr("trying again by itself")
        : phase !== "running" || !(info.perSecond > 0) ? "" : [qsTr("%1/s").arg(Ui.fileSize(info.perSecond)), timeLeft].filter((s) => s !== "").join(", ")

    function start() { backend.downloads.start(kind, file) }
    function stop() { backend.downloads.stop(key) }
    function read() { if (sha !== "") info = backend.downloads.state(kind, sha, String(file.name || "")) }

    property string counted: ""
    function count() {
        const k = visible && sha !== "" ? key : ""
        if (k === counted)
            return
        const was = counted
        counted = k
        if (k !== "") backend.downloads.shows(k, true)
        if (was !== "") backend.downloads.shows(was, false)
    }
    onKeyChanged: { read(); count() }
    onVisibleChanged: count()
    Component.onCompleted: { read(); count() }
    Component.onDestruction: if (counted !== "") backend.downloads.shows(counted, false)
    Connections {
        target: di.sha !== "" ? backend.downloads : null
        function onChanged(key) { if (key === di.key) di.read() }
    }

    // what a screen reader hears by itself: each quarter, and each change of state
    readonly property string spoken: phase === "" || (phase === "done" && !info.recent) ? "" : phase === "running" && info.started && !info.saving
        ? qsTr("Downloading, %1%").arg(Math.floor(fraction * 4) * 25) : status
    onSpokenChanged: if (spoken !== "" && visible && (info.opened || !active)) Accessible.announce(spoken)
    Accessible.ignored: true
}
