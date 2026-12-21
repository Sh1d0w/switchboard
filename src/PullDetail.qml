import QtQuick
import Switchboard
import QtQuick.Controls
import QtQuick.Layouts

// One request, previewed in full (the server's /pulls/{repo}/{n}/preview): its description,
// commits and files, checks (a failing one opened up), reviews and threads (read-only), the
// agent, the related requests in merge order, and the merge bar. A merge is only ever this
// click, at the head the user has seen, and only with every gate green: a push while the
// user reads asks them to look at the new commit first.
Item {
    id: pd
    objectName: "pullDetail"
    property string repo: ""
    property int number: 0
    property var row: null // the list's row, shown while the preview loads
    signal back()
    signal chatOpened()
    signal openOther(string repo, int number)

    property var pv: null
    property string error: ""
    property bool loading: false
    property string seen: "" // the head the user has looked at
    property string method: "squash"
    property bool merging: false
    property bool confirming: false // the merge's confirm step, where the method is picked
    property bool confirmArmed: false // (the confirm sits where the click that opened it was: a double-click mustn't merge)
    onConfirmingChanged: { confirmArmed = false; if (confirming) armConfirm.restart() }
    property string mergeError: ""
    property string pendingLink: ""
    property double now: Date.now()

    readonly property bool open: !!pv && pv.state === "open"
    readonly property bool moved: open && seen !== "" && pv.head_sha !== seen
    readonly property bool canMerge: open && pv.mergeable && !moved && !merging
    readonly property var methods: pv && pv.kind === "merge_request"
        ? [{ key: "merge", label: qsTr("Merge commit") }, { key: "squash", label: qsTr("Squash and merge") }]
        : [{ key: "merge", label: qsTr("Merge commit") }, { key: "squash", label: qsTr("Squash and merge") }, { key: "rebase", label: qsTr("Rebase and merge") }]
    function methodAt(sha) {
        return ({ merge: qsTr("Merge at %1"), squash: qsTr("Squash and merge at %1"), rebase: qsTr("Rebase and merge at %1") }[method] || qsTr("Merge at %1")).arg(sha)
    }
    readonly property var commits: pv ? (pv.commits || []).slice().reverse() : [] // newest first
    readonly property var runs: pv && pv.checks ? (pv.checks.runs || []) : []
    readonly property var failing: runs.filter(r => r.status === "failing")
    readonly property var pending: runs.filter(r => r.status === "pending")
    readonly property var passed: runs.filter(r => r.status === "passing")
    readonly property string title: pv ? pv.title : row ? (row.title || "") : ""

    component SectionLabel: Text {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        elide: Text.ElideRight
        color: Ui.muted
        font.pixelSize: Ui.fontSmall
        font.weight: Font.Medium
        font.capitalization: Font.AllUppercase
        font.letterSpacing: 0.6
    }

    function short(sha) { return (sha || "").slice(0, 7) }
    function ago(iso) {
        const t = Date.parse(iso || "")
        if (isNaN(t)) return ""
        const s = Math.max(0, (pd.now - t) / 1000)
        if (s < 60) return qsTr("just now")
        if (s < 3600) return qsTr("%1 min ago").arg(Math.round(s / 60))
        if (s < 86400) return qsTr("%1 h ago").arg(Math.round(s / 3600))
        return new Date(t).toLocaleDateString(Qt.locale(), Locale.ShortFormat)
    }
    function duration(sec) {
        if (!sec) return ""
        return sec < 60 ? qsTr("%1s").arg(sec) : qsTr("%1m %2s").arg(Math.floor(sec / 60)).arg(String(sec % 60).padStart(2, "0"))
    }
    property string projectId
    Component.onCompleted: { projectId = backend.projectId; load(false) } // (taken once: the open project may change under the detail)
    onCanMergeChanged: if (!canMerge) confirming = false
    function path() { return "/projects/" + pd.projectId + "/pulls/" + encodeURIComponent(pd.repo) + "/" + pd.number }
    function load(refresh) {
        if (pd.repo === "" || pd.loading) return
        pd.loading = true
        const want = pd.repo + "#" + pd.number
        backend.request("GET", path() + "/preview" + (refresh ? "?refresh=1" : ""), null, (err, data) => {
            if (want !== pd.repo + "#" + pd.number) return
            pd.loading = false
            pd.now = Date.now()
            if (err) {
                pd.error = err
                return
            }
            pd.error = ""
            pd.pv = data
            if (pd.seen === "") pd.seen = data.head_sha
        })
    }
    function merge() {
        if (!pd.canMerge) return
        pd.confirming = false
        pd.merging = true
        pd.mergeError = ""
        const want = pd.repo + "#" + pd.number
        backend.request("POST", path() + "/merge", { sha: pd.pv.head_sha, method: pd.method }, (err, data) => {
            if (want !== pd.repo + "#" + pd.number) return
            pd.merging = false
            if (err) {
                pd.mergeError = err
                return pd.load(true)
            }
            pd.pv = data
            backend.loadPulls()
        })
    }
    function reviewNew() {
        pd.seen = pd.pv.head_sha
        pd.confirming = false
        pd.jump(commitsSec)
    }
    function jump(item) { flick.contentY = Math.max(0, Math.min(item.y, flick.contentHeight - flick.height)) }
    function gateText(g) {
        if (g.key === "checks" && pv) {
            const n = runs.length
            const why = failing.length === 1 ? " · " + failing[0].name : failing.length > 1 ? " · " + qsTr("%n failing", "", failing.length) : ""
            return n > 0 ? qsTr("Checks %1/%2").arg(passed.length).arg(n) + why : qsTr("Checks")
        }
        if (g.key === "threads" && pv)
            return g.ok ? qsTr("Threads resolved") : pv.unresolved === 1 ? qsTr("1 open thread") : qsTr("%1 open threads").arg(pv.unresolved || 0)
        return g.label
    }

    // what keeps it from merging, as the merge bar says it ("ui-tests failing, 1 open thread")
    function blockers() {
        if (!pv) return ""
        const out = []
        for (const g of pv.gates || []) {
            if (g.ok || g.key === "open") continue
            switch (g.key) {
            case "checks": out.push(failing.length ? qsTr("%1 failing").arg(failing.map(r => r.name).join(", "))
                                   : pending.length ? qsTr("checks still running") : qsTr("no passing checks")); break
            case "conflict": out.push(qsTr("conflicts with %1").arg(pv.base)); break
            case "draft": out.push(qsTr("still a draft")); break
            case "advisor": out.push(pv.agent.advisor === "running" ? qsTr("the advisor is still reviewing")
                                     : pv.agent.advisor === "stale" ? qsTr("the advisor reviewed an older commit") : qsTr("no advisor review yet")); break
            case "changes": out.push(pv.reviews_note ? pv.reviews_note : qsTr("changes requested")); break
            case "threads": out.push(pv.threads_note ? pv.threads_note : pv.unresolved === 1 ? qsTr("1 open thread") : qsTr("%1 open threads").arg(pv.unresolved)); break
            default: out.push(g.detail || g.label)
            }
        }
        return out.join(", ")
    }

    onRepoChanged: reset()
    onNumberChanged: reset()
    function reset() { pv = null; error = ""; seen = ""; mergeError = ""; pendingLink = ""; merging = false; confirming = false; method = "squash"; loading = false; flick.contentY = 0; load(false) }
    // a push, a check or a review while the user reads: seen on the next look (the server
    // reads the host again only when the request changed there)
    Timer { interval: 30000; repeat: true; running: pd.visible && pd.open && !pd.merging; onTriggered: pd.load(false) }
    onVisibleChanged: if (visible && pv && open && !merging) load(false) // (back from another view: read it now, not in 30 s)
    Timer { interval: 30000; repeat: true; running: pd.visible; onTriggered: pd.now = Date.now() }
    Timer { id: armConfirm; interval: Qt.styleHints.mouseDoubleClickInterval + 100; onTriggered: pd.confirmArmed = true }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout { // the request
            Layout.fillWidth: true
            Layout.leftMargin: 8
            Layout.rightMargin: 12
            Layout.topMargin: 10
            spacing: 6
            IconButton { objectName: "pullBack"; icon: "arrow-left"; tip: qsTr("All pull requests"); onClicked: pd.back() }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                RowLayout {
                    spacing: 8
                    Layout.fillWidth: true
                    Text {
                        objectName: "pullTitle"
                        Layout.fillWidth: implicitWidth > parent.width - 140
                        textFormat: Text.PlainText
                        text: pd.title
                        elide: Text.ElideRight
                        color: Ui.strong
                        font.pixelSize: Ui.fontLarge
                        font.weight: Font.DemiBold
                    }
                    Chip {
                        visible: !!pd.pv
                        readonly property var look: pd.pv ? Ui.prLook(pd.pv.state, !!pd.pv.draft) : ({ text: "", tint: Ui.muted })
                        text: pd.pv && pd.pv.state === "open" && !pd.pv.draft ? qsTr("Ready for review") : look.text
                        tint: look.tint
                        filled: true
                        ink: Ui.light ? Ui.ink(tint) : Qt.lighter(tint, 1.15)
                    }
                    Item { Layout.fillWidth: true }
                }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall + 1
                    text: {
                        const p = pd.pv
                        const out = [qsTr("%1 #%2").arg(pd.repo).arg(pd.number)]
                        if (p) {
                            out.push(p.base + " ← " + p.branch)
                            out.push(qsTr("head %1").arg(pd.short(p.head_sha)))
                            out.push((p.commits || []).length === 1 ? qsTr("1 commit") : qsTr("%1 commits").arg((p.commits || []).length))
                            out.push((p.changed_files === 1 ? qsTr("1 file") : qsTr("%1 files").arg(p.changed_files)) + "  +" + p.additions + " −" + p.deletions)
                        }
                        return out.join("  ·  ")
                    }
                }
            }
            PrimaryButton {
                objectName: "pullOpenChatButton"
                visible: !!pd.pv && pd.pv.agent && (backend.threads, backend.chatTitle(pd.pv.agent.thread_id) !== "")
                quiet: true
                icon: "message-square"
                text: qsTr("Open chat")
                onClicked: { backend.selectThread(pd.pv.agent.thread_id); pd.chatOpened() }
            }
            IconButton {
                objectName: "pullInBrowser"
                visible: !!pd.pv && !!pd.pv.url
                icon: "external-link"
                tip: qsTr("Open on GitHub/GitLab")
                onClicked: backend.openLink(pd.pv.url)
            }
            IconButton {
                objectName: "pullDetailReload"
                icon: "refresh-cw"; iconSize: 14; tip: qsTr("Check again on GitHub/GitLab")
                enabled: !pd.loading
                onClicked: pd.load(true)
                RotationAnimator on rotation { running: pd.loading; from: 0; to: 360; duration: 900; loops: Animation.Infinite; onStopped: if (target) target.rotation = 0 }
            }
        }

        Flow { // the gates
            id: gates
            objectName: "pullGates"
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            Layout.topMargin: 10
            spacing: 6
            visible: !!pd.pv
            Repeater {
                model: pd.pv ? pd.pv.gates.filter(g => g.key !== "open") : []
                delegate: Chip {
                    required property var modelData
                    objectName: "pullGate"
                    icon: modelData.ok ? "circle-check" : modelData.key === "checks" && pd.pending.length && !pd.failing.length ? "loader" : "circle-x"
                    turning: !modelData.ok && modelData.key === "checks" && pd.pending.length > 0 && !pd.failing.length
                    text: pd.gateText(modelData)
                    tint: modelData.ok ? Ui.ok : modelData.key === "advisor" || modelData.key === "draft" ? Ui.warn : Ui.bad
                    tip: modelData.detail || ""
                    maximumWidth: gates.width // (a single very long run name elides; the tip has it)
                }
            }
        }

        ErrorBanner { // a failed re-read while the last answer stays on screen
            objectName: "pullPollError"
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            Layout.topMargin: 8
            text: pd.pv ? pd.error : ""
            onDismissed: pd.error = ""
        }

        Row { // jump bar
            id: jumps
            objectName: "pullJumps"
            Layout.fillWidth: true
            Layout.leftMargin: 10
            Layout.topMargin: 8
            visible: !!pd.pv
            spacing: 2
            readonly property var items: !pd.pv ? [] : [
                { label: qsTr("Overview"), n: -1, target: overviewSec },
                { label: qsTr("Commits & files"), n: (pd.pv.commits || []).length, target: commitsSec },
                { label: qsTr("Checks"), n: pd.runs.length, target: checksSec },
                { label: qsTr("Reviews"), n: (pd.pv.reviews || []).length + (pd.pv.threads || []).length, target: reviewsSec },
                { label: qsTr("Agent"), n: -1, target: agentSec },
                { label: qsTr("Related"), n: (pd.pv.related || []).length, target: relatedSec, hide: (pd.pv.related || []).length < 2 }
            ].filter(x => !x.hide)
            readonly property int at: {
                if (flick.contentY >= flick.contentHeight - flick.height - 2 && flick.contentY > 0) return items.length - 1
                let k = 0
                for (let i = 0; i < items.length; i++)
                    if (items[i].target.y <= flick.contentY + 24) k = i
                return k
            }
            Repeater {
                model: jumps.items
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    readonly property bool current: jumps.at === index
                    width: jl.implicitWidth + 20
                    height: 30
                    radius: Math.max(Ui.smallRadius, 6)
                    color: jh.hovered ? Ui.selection : "transparent"
                    Text {
                        id: jl
                        anchors.centerIn: parent
                        textFormat: Text.PlainText
                        text: modelData.label + (modelData.n > 0 ? "  " + modelData.n : "")
                        color: parent.current ? Ui.strong : Ui.muted
                        font.pixelSize: Ui.fontSmall + 1
                        font.weight: parent.current ? Font.DemiBold : Font.Normal
                    }
                    Rectangle { visible: parent.current; anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter; width: jl.implicitWidth; height: 2; radius: 1; color: Ui.accent }
                    HoverHandler { id: jh; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: pd.jump(modelData.target) }
                }
            }
        }
        Rectangle { Layout.fillWidth: true; height: 1; color: Ui.line; visible: jumps.visible }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            Text { // loading, or why not
                anchors.centerIn: parent
                width: Math.min(parent.width - 48, 420)
                visible: !pd.pv
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: pd.error !== "" ? pd.error : qsTr("Reading the request from GitHub/GitLab…")
                color: pd.error !== "" ? Ui.bad : Ui.muted
                font.pixelSize: Ui.fontBody
            }

            Flickable {
                id: flick
                anchors.fill: parent
                visible: !!pd.pv
                clip: true
                contentWidth: width
                contentHeight: body.implicitHeight + 24
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                Behavior on contentY { enabled: !wheel.active; NumberAnimation { duration: Ui.fast; easing.type: Easing.OutCubic } }

                ColumnLayout {
                    id: body
                    x: 16
                    y: 12
                    width: flick.width - 32
                    spacing: 18

                    // ---- overview: the description, as the host renders it
                    ColumnLayout {
                        id: overviewSec
                        Layout.fillWidth: true
                        spacing: 8
                        SectionLabel { text: qsTr("Description") }
                        Item {
                            id: descBox
                            Layout.fillWidth: true
                            readonly property bool has: !!pd.pv && (pd.pv.description_html || "").trim() !== ""
                            readonly property real overflow: has ? Math.max(0, desc.contentsSize.height - height) : 0 // (past the cap the page scrolls itself)
                            implicitHeight: has ? Math.max(60, Math.min(desc.contentsSize.height, 4000)) : empty.implicitHeight
                            Text { id: empty; visible: !parent.has; text: qsTr("No description."); color: Ui.muted; font.pixelSize: Ui.fontBody; textFormat: Text.PlainText }
                            SandboxView {
                                id: desc
                                objectName: "pullDescription"
                                visible: parent.has
                                anchors.fill: parent
                                kind: "pr"
                                backgroundColor: Ui.sidebar
                                source: parent.has ? pd.page(pd.pv.description_html) : ""
                                onLinkRequested: (url) => pd.pendingLink = url
                            }
                            Item { // the wheel scrolls the page while it can, then the request
                                anchors.fill: parent
                                WheelHandler {
                                    id: wheel
                                    onWheel: (e) => {
                                        const dy = -e.angleDelta.y * 0.8
                                        const y = desc.scrollPosition.y, over = descBox.overflow
                                        if (over > 0 && ((dy > 0 && y < over - 0.5) || (dy < 0 && y > 0.5)))
                                            desc.runJavaScript("window.scrollBy(0," + Math.round(dy) + ")")
                                        else
                                            flick.contentY = Math.max(0, Math.min(flick.contentY + dy, flick.contentHeight - flick.height))
                                    }
                                }
                            }
                        }
                        Text {
                            objectName: "descContinues"
                            visible: descBox.overflow > 0
                            Layout.fillWidth: true
                            text: qsTr("The description is longer than its box: scroll over it to read the rest.")
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                        }
                    }

                    // ---- commits and files
                    ColumnLayout {
                        id: commitsSec
                        Layout.fillWidth: true
                        spacing: 8
                        SectionLabel { text: pd.commits.length === 1 ? qsTr("Commits · 1") : qsTr("Commits · %1, newest first").arg(pd.commits.length) }
                        SettingsCard {
                            padding: 0
                            spacing: 0
                            Repeater {
                                model: pd.commits
                                delegate: RowLayout {
                                    required property var modelData
                                    required property int index
                                    Layout.fillWidth: true
                                    Layout.leftMargin: 14
                                    Layout.rightMargin: 14
                                    Layout.topMargin: 8
                                    Layout.bottomMargin: 8
                                    spacing: 12
                                    Text { text: pd.short(modelData.sha); color: modelData.sha === pd.pv.head_sha ? Ui.accent : Ui.link; font.family: Ui.mono; font.pixelSize: Ui.fontSmall + 1; textFormat: Text.PlainText }
                                    Text { Layout.fillWidth: true; text: modelData.title; elide: Text.ElideRight; color: Ui.text; font.pixelSize: Ui.fontBody; textFormat: Text.PlainText }
                                    Text {
                                        text: [modelData.author, pd.ago(modelData.at)].filter(x => x).join(" · ") + (modelData.sha === pd.pv.head_sha ? "  ·  " + qsTr("head") : "")
                                        color: Ui.muted; font.pixelSize: Ui.fontSmall; textFormat: Text.PlainText
                                    }
                                }
                            }
                        }
                        SectionLabel {
                            Layout.topMargin: 6
                            text: qsTr("Files · %1").arg(pd.pv ? pd.pv.changed_files : 0) + (pd.pv ? "   +" + pd.pv.additions + " −" + pd.pv.deletions : "")
                        }
                        SettingsCard {
                            padding: 0
                            spacing: 0
                            Repeater {
                                model: pd.pv ? pd.pv.files : []
                                delegate: RowLayout {
                                    required property var modelData
                                    Layout.fillWidth: true
                                    Layout.leftMargin: 14
                                    Layout.rightMargin: 14
                                    Layout.topMargin: 6
                                    Layout.bottomMargin: 6
                                    spacing: 10
                                    Icon { name: "file"; size: 14; color: Ui.muted }
                                    Text { Layout.fillWidth: true; text: modelData.path; elide: Text.ElideMiddle; color: Ui.text; font.family: Ui.mono; font.pixelSize: Ui.fontSmall + 1; textFormat: Text.PlainText }
                                    Text { text: "+" + modelData.additions; color: Ui.ok; font.family: Ui.mono; font.pixelSize: Ui.fontSmall + 1; textFormat: Text.PlainText }
                                    Text { text: "−" + modelData.deletions; color: Ui.bad; font.family: Ui.mono; font.pixelSize: Ui.fontSmall + 1; textFormat: Text.PlainText }
                                }
                            }
                        }
                        Text { visible: !!pd.pv && !!pd.pv.files_truncated; text: qsTr("Only the first files are listed: the rest are on GitHub/GitLab."); color: Ui.muted; font.pixelSize: Ui.fontSmall; textFormat: Text.PlainText }
                    }

                    // ---- checks: the failing ones opened up
                    ColumnLayout {
                        id: checksSec
                        Layout.fillWidth: true
                        spacing: 8
                        SectionLabel {
                            text: pd.runs.length === 0 ? qsTr("Checks") : qsTr("Checks · %1 of %2 passed on %3").arg(pd.passed.length).arg(pd.runs.length).arg(pd.short(pd.pv ? pd.pv.head_sha : ""))
                        }
                        Text {
                            visible: !!pd.pv && (pd.runs.length === 0 || !!pd.pv.checks.note)
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                            text: pd.pv && pd.pv.checks.note ? pd.pv.checks.note : qsTr("No checks ran on this commit.")
                            color: Ui.muted
                            font.pixelSize: Ui.fontBody
                        }
                        Repeater {
                            model: pd.failing
                            delegate: SettingsCard {
                                id: fc
                                required property var modelData
                                objectName: "pullFailingCheck"
                                tone: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.06)
                                padding: 14
                                spacing: 10
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    Icon { name: "circle-x"; color: Ui.bad; size: 16 }
                                    Text { text: fc.modelData.name; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold; textFormat: Text.PlainText }
                                    Text {
                                        Layout.fillWidth: true
                                        text: fc.modelData.seconds ? qsTr("failed after %1").arg(pd.duration(fc.modelData.seconds)) : qsTr("failed")
                                        color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; textFormat: Text.PlainText
                                    }
                                    PrimaryButton { visible: !!fc.modelData.url; quiet: true; flat: true; text: qsTr("Log"); trailingIcon: "external-link"; onClicked: backend.openLink(fc.modelData.url) }
                                }
                                Repeater {
                                    model: fc.modelData.annotations || []
                                    delegate: ColumnLayout {
                                        required property var modelData
                                        Layout.fillWidth: true
                                        spacing: 2
                                        Text { text: modelData.path + (modelData.line ? ":" + modelData.line : ""); color: Ui.link; font.family: Ui.mono; font.pixelSize: Ui.fontSmall + 1; textFormat: Text.PlainText }
                                        Text { Layout.fillWidth: true; text: modelData.message; wrapMode: Text.Wrap; color: Ui.text; font.pixelSize: Ui.fontBody; textFormat: Text.PlainText }
                                    }
                                }
                                Rectangle {
                                    visible: !!fc.modelData.log_tail
                                    Layout.fillWidth: true
                                    implicitHeight: Math.min(logText.implicitHeight + 16, 260)
                                    radius: Ui.blockRadius
                                    color: Ui.bg
                                    clip: true
                                    Flickable {
                                        anchors.fill: parent
                                        anchors.margins: 8
                                        contentHeight: logText.implicitHeight
                                        contentY: Math.max(0, contentHeight - height) // (the end of the log is where it failed)
                                        clip: true
                                        Text { id: logText; width: parent.width; text: fc.modelData.log_tail || ""; wrapMode: Text.WrapAnywhere; color: Ui.text; font.family: Ui.mono; font.pixelSize: Ui.fontSmall; textFormat: Text.PlainText }
                                    }
                                }
                            }
                        }
                        SettingsCard {
                            visible: pd.passed.length + pd.pending.length > 0
                            padding: 0
                            spacing: 0
                            Repeater {
                                model: pd.pending.concat(pd.passed)
                                delegate: RowLayout {
                                    required property var modelData
                                    Layout.fillWidth: true
                                    Layout.leftMargin: 14
                                    Layout.rightMargin: 14
                                    Layout.topMargin: 6
                                    Layout.bottomMargin: 6
                                    spacing: 10
                                    Icon { name: modelData.status === "pending" ? "loader" : "circle-check"; color: modelData.status === "pending" ? Ui.warn : Ui.ok; size: 14 }
                                    Text { Layout.fillWidth: true; text: modelData.name; elide: Text.ElideRight; color: Ui.text; font.pixelSize: Ui.fontBody; textFormat: Text.PlainText }
                                    Text { text: modelData.status === "pending" ? qsTr("running") : pd.duration(modelData.seconds); color: Ui.muted; font.pixelSize: Ui.fontSmall; textFormat: Text.PlainText }
                                }
                            }
                        }
                    }

                    // ---- reviews and threads, read-only (replies stay on the host or with the agent)
                    ColumnLayout {
                        id: reviewsSec
                        Layout.fillWidth: true
                        spacing: 8
                        SectionLabel {
                            text: {
                                const th = pd.pv ? (pd.pv.threads || []).length : 0
                                const parts = [qsTr("Reviews")]
                                if (th) parts.push(pd.pv.unresolved ? (pd.pv.unresolved === 1 ? qsTr("1 thread open") : qsTr("%1 threads open").arg(pd.pv.unresolved))
                                                                    : th === 1 ? qsTr("1 thread, resolved") : qsTr("%1 threads, resolved").arg(th))
                                return parts.join(" · ") + "   " + qsTr("read-only")
                            }
                        }
                        Text {
                            visible: !!pd.pv && (pd.pv.reviews || []).length === 0 && (pd.pv.threads || []).length === 0
                            text: pd.pv && pd.pv.threads_note ? pd.pv.threads_note : qsTr("No reviews yet.")
                            color: Ui.muted; font.pixelSize: Ui.fontBody; textFormat: Text.PlainText
                        }
                        Repeater {
                            model: pd.pv ? pd.pv.reviews : []
                            delegate: RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                spacing: 8
                                Icon {
                                    name: modelData.state === "approved" ? "circle-check" : modelData.state === "changes_requested" ? "circle-x" : "message-square"
                                    color: modelData.state === "approved" ? Ui.ok : modelData.state === "changes_requested" ? Ui.bad : Ui.muted
                                    size: 16
                                }
                                Text {
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    textFormat: Text.PlainText
                                    color: Ui.text
                                    font.pixelSize: Ui.fontBody
                                    text: modelData.author + "  " + (modelData.state === "approved" ? qsTr("approved") : modelData.state === "changes_requested" ? qsTr("asked for changes")
                                                                     : modelData.state === "dismissed" ? qsTr("dismissed") : qsTr("commented"))
                                          + (modelData.body ? ": " + modelData.body : "")
                                }
                                Text { text: pd.ago(modelData.at); color: Ui.muted; font.pixelSize: Ui.fontSmall; textFormat: Text.PlainText }
                            }
                        }
                        Repeater {
                            model: pd.pv ? pd.pv.threads : []
                            delegate: SettingsCard {
                                id: tc
                                required property var modelData
                                padding: 14
                                spacing: 10
                                RowLayout {
                                    Layout.fillWidth: true
                                    Text {
                                        Layout.fillWidth: true
                                        text: (tc.modelData.path || qsTr("The request")) + (tc.modelData.line ? "  ·  " + qsTr("line %1").arg(tc.modelData.line) : "")
                                        elide: Text.ElideMiddle; color: Ui.muted; font.family: Ui.mono; font.pixelSize: Ui.fontSmall + 1; textFormat: Text.PlainText
                                    }
                                    Chip { text: tc.modelData.resolved ? qsTr("resolved") : qsTr("open"); tint: tc.modelData.resolved ? Ui.ok : Ui.warn }
                                }
                                Repeater {
                                    model: tc.modelData.comments || []
                                    delegate: RowLayout {
                                        required property var modelData
                                        Layout.fillWidth: true
                                        spacing: 10
                                        Rectangle {
                                            Layout.alignment: Qt.AlignTop
                                            width: 24; height: 24; radius: 12
                                            color: Qt.rgba(Ui.agent.r, Ui.agent.g, Ui.agent.b, 0.18)
                                            Text { anchors.centerIn: parent; text: (modelData.author || "?").charAt(0).toUpperCase(); color: Ui.agent; font.pixelSize: Ui.fontSmall; font.weight: Font.DemiBold; textFormat: Text.PlainText }
                                        }
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 2
                                            Text { Layout.fillWidth: true; text: modelData.body; wrapMode: Text.Wrap; color: Ui.text; font.pixelSize: Ui.fontBody; textFormat: Text.PlainText }
                                            Text { text: [modelData.author, pd.ago(modelData.at)].filter(x => x).join(" · "); color: Ui.muted; font.pixelSize: Ui.fontSmall; textFormat: Text.PlainText }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // ---- the agent that opened it
                    ColumnLayout {
                        id: agentSec
                        Layout.fillWidth: true
                        spacing: 8
                        SectionLabel { text: qsTr("Agent") }
                        SettingsCard {
                            padding: 14
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10
                                IconTile { icon: "bot"; size: 28; tint: Ui.agent }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text { Layout.fillWidth: true; text: pd.pv && pd.pv.agent.title ? pd.pv.agent.title : qsTr("An agent"); elide: Text.ElideRight; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold; textFormat: Text.PlainText }
                                    Text {
                                        Layout.fillWidth: true
                                        elide: Text.ElideRight
                                        textFormat: Text.PlainText
                                        color: Ui.muted
                                        font.pixelSize: Ui.fontSmall + 1
                                        text: {
                                            if (!pd.pv) return ""
                                            const a = pd.pv.agent
                                            const adv = { reviewed: qsTr("advisor reviewed"), running: qsTr("advisor reviewing"), missing: qsTr("no advisor review yet"), stale: qsTr("advisor reviewed an older commit"), none: qsTr("no advisor in this project") }[a.advisor] || ""
                                            return [a.role, a.status, adv].filter(x => x).join("  ·  ")
                                        }
                                    }
                                }
                                PrimaryButton {
                                    visible: !!pd.pv && (backend.threads, backend.chatTitle(pd.pv.agent.thread_id) !== "")
                                    quiet: true
                                    text: qsTr("Open chat")
                                    onClicked: { backend.selectThread(pd.pv.agent.thread_id); pd.chatOpened() }
                                }
                            }
                        }
                    }

                    // ---- the same work in the other repositories, in merge order
                    ColumnLayout {
                        id: relatedSec
                        Layout.fillWidth: true
                        visible: !!pd.pv && (pd.pv.related || []).length > 1
                        spacing: 8
                        SectionLabel { text: qsTr("Related · %1 requests, merge order: the project's repository order").arg(pd.pv ? (pd.pv.related || []).length : 0) }
                        SettingsCard {
                            padding: 0
                            spacing: 0
                            Repeater {
                                model: pd.pv ? pd.pv.related : []
                                delegate: Item {
                                    id: rr
                                    required property var modelData
                                    Layout.fillWidth: true
                                    implicitHeight: rl.implicitHeight + 16
                                    Rectangle { anchors.fill: parent; anchors.margins: 3; radius: 6; color: rh.hovered && !rr.modelData.current ? Ui.selection : "transparent" }
                                    RowLayout {
                                        id: rl
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.leftMargin: 14
                                        anchors.rightMargin: 14
                                        spacing: 10
                                        Rectangle {
                                            width: 22; height: 22; radius: 11
                                            color: rr.modelData.current ? Ui.accentSoft : Ui.raised
                                            Text { anchors.centerIn: parent; text: rr.modelData.order; color: rr.modelData.current ? Ui.accent : Ui.muted; font.pixelSize: Ui.fontSmall; font.weight: Font.DemiBold; textFormat: Text.PlainText }
                                        }
                                        Text { text: qsTr("%1 #%2").arg(rr.modelData.repo).arg(rr.modelData.number); color: Ui.strong; font.pixelSize: Ui.fontBody; textFormat: Text.PlainText }
                                        Text {
                                            Layout.fillWidth: true
                                            elide: Text.ElideRight
                                            text: (rr.modelData.current ? qsTr("this request") : rr.modelData.title) + "  ·  " + pd.short(rr.modelData.head_sha)
                                            color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; textFormat: Text.PlainText
                                        }
                                        Chip {
                                            readonly property var look: rr.modelData.state === "open" ? Ui.checksLook(rr.modelData.checks || "unknown") : Ui.prLook(rr.modelData.state, false)
                                            text: look.text
                                            tint: look.tint
                                        }
                                    }
                                    HoverHandler { id: rh; cursorShape: rr.modelData.current ? Qt.ArrowCursor : Qt.PointingHandCursor }
                                    TapHandler { enabled: !rr.modelData.current; onTapped: pd.openOther(rr.modelData.repo, rr.modelData.number) }
                                }
                            }
                        }
                    }
                }
            }
        }

        Rectangle { // a link in the description: only the user opens it
            Layout.fillWidth: true
            visible: pd.pendingLink !== ""
            implicitHeight: 48
            color: Ui.surface
            Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: Ui.line }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 10
                spacing: 8
                Text { Layout.fillWidth: true; text: pd.pendingLink; color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono; elide: Text.ElideMiddle; textFormat: Text.PlainText }
                PrimaryButton { quiet: true; text: qsTr("Open in browser"); onClicked: { backend.openLink(pd.pendingLink); pd.pendingLink = "" } }
                IconButton { icon: "x"; tip: qsTr("Ignore"); onClicked: pd.pendingLink = "" }
            }
        }

        Rectangle { // the merge bar
            objectName: "mergeBar"
            Layout.fillWidth: true
            visible: !!pd.pv
            implicitHeight: mb.implicitHeight + 24
            color: Ui.surface
            Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: Ui.line }
            RowLayout {
                id: mb
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 16
                anchors.rightMargin: 12
                spacing: 10
                readonly property string mode: !pd.pv ? "" : pd.pv.state === "merged" ? "merged" : pd.pv.state !== "open" ? "closed"
                                              : pd.moved ? "moved" : pd.merging ? "merging" : !pd.pv.mergeable ? "blocked" : pd.confirming ? "confirm" : "ready"
                Icon {
                    name: mb.mode === "merged" || mb.mode === "confirm" ? "git-merge" : mb.mode === "ready" ? "shield-check" : mb.mode === "moved" ? "git-commit-horizontal" : mb.mode === "closed" ? "circle-x" : mb.mode === "merging" ? "loader" : "triangle-alert"
                    color: mb.mode === "merged" || mb.mode === "ready" || mb.mode === "confirm" ? Ui.ok : mb.mode === "moved" ? Ui.warn : mb.mode === "blocked" ? Ui.bad : Ui.muted
                    size: 18
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        objectName: "mergeBarText"
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        textFormat: Text.StyledText
                        color: Ui.text
                        font.pixelSize: Ui.fontBody
                        function code(s) { return "<font face=\"" + Ui.mono + "\" color=\"" + Ui.strong + "\">" + s + "</font>" }
                        text: {
                            const p = pd.pv
                            if (!p) return ""
                            const esc = s => String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;")
                            switch (mb.mode) {
                            case "merged": return qsTr("Merged.") + " " + qsTr("%1 is on %2.").arg(code(pd.short(p.head_sha))).arg(esc(p.base))
                            case "closed": return qsTr("Closed without merging.")
                            case "moved": {
                                const c = pd.commits.length ? pd.commits[0] : null
                                return qsTr("New commit since you opened this: %1 → %2").arg(code(pd.short(pd.seen))).arg(code(pd.short(p.head_sha))) + (c ? " “" + esc(c.title) + "”" : "")
                            }
                            case "merging": return qsTr("Merging at %1…").arg(code(pd.short(p.head_sha)))
                            case "confirm": return qsTr("Merge #%1 into %2 at exactly %3?").arg(pd.number).arg(esc(p.base)).arg(code(pd.short(p.head_sha)))
                            case "ready": {
                                const n = p.gates.filter(g => g.key !== "open").length
                                return (n === 1 ? qsTr("The gate is green. Merges exactly %1; refused if the branch moves.").arg(code(pd.short(p.head_sha)))
                                                : qsTr("All %1 gates green. Merges exactly %2; refused if the branch moves.").arg(n).arg(code(pd.short(p.head_sha))))
                            }
                            default: return qsTr("Can't merge yet: %1.").arg(esc(pd.blockers() || p.blocked || qsTr("a gate is red")))
                            }
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        visible: text !== ""
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        font.pixelSize: Ui.fontSmall + 1
                        color: pd.mergeError !== "" ? Ui.bad : Ui.muted
                        text: pd.mergeError !== "" ? pd.mergeError
                            : mb.mode === "moved" ? (pd.pv.checks.state === "passing" ? qsTr("You merge what you've seen: look at the new commit first.") : qsTr("Waiting for checks on %1. You merge what you've seen: look at the new commit first.").arg(pd.short(pd.pv.head_sha)))
                            : mb.mode === "confirm" ? qsTr("Pick how it merges. Nothing else merges with it.")
                            : mb.mode === "blocked" && pd.pv.agent.title ? qsTr("The agent on it: %1").arg(pd.pv.agent.title)
                            : ""
                    }
                }
                Segmented {
                    objectName: "mergeMethod"
                    visible: mb.mode === "confirm"
                    small: true
                    cellMin: 144
                    options: pd.methods
                    current: pd.method
                    onPicked: (k) => pd.method = k
                }
                PrimaryButton {
                    objectName: "reviewNewCommit"
                    visible: mb.mode === "moved"
                    text: qsTr("Review new commit")
                    onClicked: pd.reviewNew()
                }
                PrimaryButton {
                    objectName: "mergeCancel"
                    visible: mb.mode === "confirm"
                    quiet: true
                    text: qsTr("Cancel")
                    onClicked: pd.confirming = false
                }
                PrimaryButton {
                    objectName: "mergeButton"
                    visible: mb.mode === "ready" || mb.mode === "blocked" || mb.mode === "merging" || mb.mode === "moved" || mb.mode === "confirm"
                    enabled: pd.canMerge
                    busy: pd.merging
                    icon: "git-merge"
                    tone: Ui.ok
                    text: mb.mode === "confirm" ? qsTr("Confirm merge")
                        : mb.mode === "ready" || mb.mode === "merging" ? pd.methodAt(pd.short(pd.pv ? pd.pv.head_sha : "")) : qsTr("Merge")
                    onClicked: {
                        if (mb.mode !== "confirm")
                            pd.confirming = true
                        else if (pd.confirmArmed)
                            pd.merge()
                    }
                }
            }
        }
    }

    function page(html) {
        const c = (x) => x.toString()
        return "<!doctype html><html><head><meta charset=\"utf-8\"><style>"
            + "html,body{margin:0;background:" + c(Ui.sidebar) + ";color:" + c(Ui.text) + ";font:14px/1.55 system-ui,sans-serif;overflow:hidden}"
            + "body{padding:2px 2px 8px}h1,h2,h3,h4{color:" + c(Ui.strong) + ";margin:1.1em 0 .4em;line-height:1.3}h1{font-size:1.35em}h2{font-size:1.15em}h3{font-size:1.05em}"
            + "body>:first-child{margin-top:0}a{color:" + c(Ui.link) + "}p,ul,ol{margin:.4em 0 .7em}li{margin:.15em 0}"
            + "code{font-family:" + Ui.mono + ";font-size:.9em;background:" + c(Ui.surface) + ";padding:.1em .35em;border-radius:4px}"
            + "pre{background:" + c(Ui.surface) + ";padding:10px 12px;border-radius:6px;overflow:auto}pre code{padding:0;background:none}"
            + "img,video{max-width:100%;height:auto;border-radius:6px;border:1px solid " + c(Ui.line) + "}"
            + "blockquote{margin:.5em 0;padding:0 1em;border-left:3px solid " + c(Ui.line) + ";color:" + c(Ui.muted) + "}"
            + "table{border-collapse:collapse}td,th{border:1px solid " + c(Ui.line) + ";padding:4px 8px}hr{border:0;border-top:1px solid " + c(Ui.line) + "}"
            + "</style></head><body>" + html + "</body></html>"
    }
}
