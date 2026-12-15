import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Every artifact of the open project: search (title and content), filter by kind, sort,
// open one, and delete what's no longer needed (one, or a selection; deleting is for good).
// Rows follow the server's list live and animate in, out and into their new places.
Popup {
    id: br
    anchors.centerIn: Overlay.overlay
    width: Math.min(960, (parent ? parent.width : 1000) - 80)
    height: Math.min(740, (parent ? parent.height : 800) - 70)
    modal: true
    focus: true // (Esc reaches it at once)
    padding: 0
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.5) }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
        NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: Ui.slow; easing.type: Easing.OutCubic }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
    background: Rectangle { color: Ui.raised; radius: Math.max(Ui.radius, 8); border.color: Ui.line }

    // ---- state ----
    // the open artifact has an unsaved edit or notes: it isn't swapped or deleted from here
    property bool holdArtifact: false
    property string kind: ""            // "" = every kind
    property string sortKey: "updated"  // updated | created | title | size
    property bool ascending: false
    property var selected: ({})         // id -> true
    readonly property int selectedCount: Object.keys(selected).length
    property string anchorId: ""        // the artifact a shift-click range starts from
    property bool loading: false
    property bool loaded: false
    property bool deleting: false
    // Exactly one row is lit: the one under the pointer, or, after Up/Down, the keys' current
    // row (until the pointer moves again). Both used to show, so two rows were lit at once,
    // and the current row stayed lit from an earlier click or opening.
    property bool keyed: false
    property point lastPointer: Qt.point(-1, -1)
    property string error: ""
    property real now: Date.now()
    property int seq: 0                 // replies to older requests are dropped
    readonly property int pageSize: 500
    property string loadedFor: ""       // the project the rows are of
    property alias searchText: search.text
    readonly property string query: search.text.trim()
    readonly property bool filtered: query !== "" || kind !== ""

    readonly property var kinds: [
        { key: "plan", label: qsTr("Plans") }, { key: "markdown", label: qsTr("Docs") },
        { key: "code", label: qsTr("Code") }, { key: "html", label: qsTr("Pages") },
        { key: "mermaid", label: qsTr("Diagrams") }
    ]
    readonly property var kindCounts: {
        const c = {}
        for (const a of backend.artifacts) c[a.kind] = (c[a.kind] || 0) + 1
        return c
    }
    readonly property var sorts: [
        { key: "updated", label: qsTr("Last updated") }, { key: "created", label: qsTr("Created") },
        { key: "title", label: qsTr("Title") }, { key: "size", label: qsTr("Size") }
    ]

    function kindIcon(k) { return Ui.artifactIcon(k) }
    function ago(ms) {
        const s = (br.now - ms) / 1000
        if (s < 45) return qsTr("just now")
        if (s < 3600) return qsTr("%1 min ago").arg(Math.max(1, Math.round(s / 60)))
        if (s < 86400) return qsTr("%1 h ago").arg(Math.round(s / 3600))
        if (s < 172800) return qsTr("yesterday")
        if (s < 7 * 86400) return qsTr("%1 days ago").arg(Math.round(s / 86400))
        return new Date(ms).toLocaleDateString(Qt.locale(), Locale.ShortFormat)
    }
    function size(n) {
        if (n >= 1048576) return (n / 1048576).toFixed(1) + " MB"
        if (n >= 1024) return (n / 1024).toFixed(1) + " KB"
        return n + " B"
    }
    // A chat by its own name (every row is this project's); the main chat is named after it.
    function chatName(id) {
        const label = backend.chatLabel(id), project = backend.project.name || ""
        if (project !== "" && label === project) return qsTr("Main chat")
        return project !== "" && label.endsWith(", " + project) ? label.slice(0, -(project.length + 2)) : label
    }
    function editor(a) { return a === "user" ? qsTr("you") : chatName(a) }
    function esc(s) { return s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;") }
    // text as StyledText, escaped, with the search words in the accent colour
    function highlight(s) {
        const words = query.toLowerCase().split(/\s+/).filter(w => w !== "")
        if (!words.length) return esc(s)
        const re = new RegExp("(" + words.map(w => w.replace(/[.*+?^${}()|[\]\\]/g, "\\$&")).join("|") + ")", "gi")
        return s.split(re).map((part, i) => i % 2 ? "<font color=\"" + Ui.accent + "\">" + esc(part) + "</font>" : esc(part)).join("")
    }

    // ---- loading ----
    ListModel { id: rows }

    function reload() {
        if (!backend.projectId) return
        const s = ++seq
        loading = true
        const project = backend.projectId
        let path = "/projects/" + project + "/artifacts?limit=" + pageSize
            + "&sort=" + sortKey + "&order=" + (ascending ? "asc" : "desc")
        if (query) path += "&q=" + encodeURIComponent(query)
        if (kind) path += "&kind=" + kind
        backend.request("GET", path, null, (err, data) => {
            if (s !== br.seq || project !== backend.projectId) return
            br.loading = false
            br.loadedFor = project
            if (err) { br.error = err; return }
            br.error = ""
            br.sync(data || [])
            br.loaded = true
        })
    }
    // Brings the model to the new list with the fewest changes, so only rows that really
    // come, go or move animate.
    function sync(items) {
        const want = {}
        for (const a of items) want[a.id] = true
        for (let i = rows.count - 1; i >= 0; --i)
            if (!want[rows.get(i).aid]) rows.remove(i)
        for (let i = 0; i < items.length; ++i) {
            const a = items[i]
            const r = { aid: a.id, title: a.title || qsTr("Untitled"), kind: a.kind || "", snippet: a.snippet || "",
                        thread: a.thread_id || "", author: a.author || "", version: a.version || 1,
                        versions: a.versions || 1, bytes: a.size || 0, created: a.created || 0, updated: a.updated || 0 }
            if (i < rows.count && rows.get(i).aid === r.aid) { rows.set(i, r); continue }
            let j = -1
            for (let k = i + 1; k < rows.count; ++k)
                if (rows.get(k).aid === r.aid) { j = k; break }
            if (j >= 0) { rows.move(j, i, 1); rows.set(i, r) }
            else rows.insert(i, r)
        }
        const keep = {}
        for (const id in selected) if (want[id]) keep[id] = true
        if (Object.keys(keep).length !== selectedCount) selected = keep
        if (list.currentIndex >= rows.count) list.currentIndex = rows.count - 1
        if (anchorId !== "" && !want[anchorId]) anchorId = ""
    }
    Timer { id: soon; interval: 160; onTriggered: br.reload() }
    Timer { interval: 30000; repeat: true; running: br.opened; onTriggered: br.now = Date.now() }

    onQueryChanged: soon.restart()
    onKindChanged: reload()
    onSortKeyChanged: reload()
    onAscendingChanged: reload()
    onOpened: {
        now = Date.now()
        selected = ({})
        list.currentIndex = -1 // (none lit from last time)
        keyed = false
        reload()
        search.forceActiveFocus()
        search.selectAll()
    }
    Connections {
        target: backend
        function onArtifactsChanged() { if (br.opened) soon.restart() } // created, updated or deleted anywhere
        function onProjectChanged() { // (also fires when the same project's settings change)
            if (backend.projectId === br.loadedFor) return
            rows.clear()
            br.loaded = false
            br.selected = ({})
            br.anchorId = ""
            if (br.opened) br.reload()
        }
    }

    // ---- selection and actions ----
    function setSelected(id, on) {
        const s = Object.assign({}, selected)
        if (on) s[id] = true
        else delete s[id]
        selected = s
    }
    function rowOf(id) {
        for (let i = 0; i < rows.count; ++i) if (rows.get(i).aid === id) return i
        return -1
    }
    // from the anchor's row (wherever it is now) to row `to`
    function selectRange(to) {
        const from = rowOf(anchorId)
        if (from < 0 || to < 0 || to >= rows.count) return false
        const s = Object.assign({}, selected)
        for (let i = Math.min(from, to); i <= Math.max(from, to); ++i) s[rows.get(i).aid] = true
        selected = s
        return true
    }
    function selectAll() {
        const s = {}
        for (let i = 0; i < rows.count; ++i) s[rows.get(i).aid] = true
        selected = s
    }
    function clicked(row, modifiers) {
        const id = rows.get(row).aid
        list.currentIndex = row
        keyed = false // (the pointer leads)
        list.forceActiveFocus() // Space, Ctrl+A and Delete act on the list from now on
        if ((modifiers & Qt.ShiftModifier) && selectRange(row)) return
        if ((modifiers & Qt.ControlModifier) || (modifiers & Qt.ShiftModifier) || selectedCount > 0) { setSelected(id, !selected[id]); anchorId = id }
        else openRow(row)
    }
    // Rows scrolled out of the list's view are only clipped, not gone: they still sit under
    // the bar and header above it, so a tap there must not reach them.
    function inView(item, point) {
        const y = item.mapToItem(list, point.position.x, point.position.y).y
        return y >= 0 && y <= list.height
    }
    function openRow(row) {
        if (row < 0 || row >= rows.count) return
        if (holdArtifact && rows.get(row).aid === backend.artifact.id) { close(); return } // (already showing, with its edit)
        if (holdArtifact) { backend.toast(qsTr("Save or cancel the edit (or send the comment) first.")); return }
        backend.openArtifact(rows.get(row).aid, 0, false, true)
        close()
    }
    function remove(ids) {
        if (!ids.length || deleting) return
        if (holdArtifact && ids.indexOf(backend.artifact.id) >= 0) { backend.toast(qsTr("Save or cancel the edit (or send the comment) first.")); return }
        deleting = true
        backend.request("POST", "/projects/" + backend.projectId + "/artifacts/delete", { ids: ids }, (err, data) => {
            br.deleting = false
            if (err) { br.notify(qsTr("Couldn't delete: %1").arg(err), true); return }
            backend.artifactsAreGone(ids) // (their cards in the chat; the server's event says the same)
            const gone = {}
            for (const id of ids) gone[id] = true
            for (let i = rows.count - 1; i >= 0; --i) if (gone[rows.get(i).aid]) rows.remove(i)
            br.selected = ({})
            br.notify(ids.length === 1 ? qsTr("Deleted 1 artifact") : qsTr("Deleted %1 artifacts").arg(ids.length), false)
        })
    }
    property string notice: ""
    property bool noticeBad: false
    function notify(text, bad) { notice = text; noticeBad = bad; noticeTimer.restart() }
    Timer { id: noticeTimer; interval: 3200; onTriggered: br.notice = "" }

    // ---- layout ----
    contentItem: ColumnLayout {
        spacing: 0

        // header
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 22
            Layout.rightMargin: 14
            Layout.topMargin: 18
            spacing: 10
            Column {
                Layout.fillWidth: true
                spacing: 3
                Text { textFormat: Text.PlainText; text: qsTr("Artifacts"); color: Ui.strong; font.pixelSize: Ui.fontTitle; font.weight: Font.DemiBold }
                Text {
                    textFormat: Text.PlainText
                    width: parent.width
                    elide: Text.ElideRight
                    text: (backend.project.name || "") + "  ·  " + (backend.artifacts.length === 1 ? qsTr("1 artifact") : qsTr("%1 artifacts").arg(backend.artifacts.length))
                    color: Ui.muted
                    font.pixelSize: Ui.fontBody
                }
            }
            CloseButton { objectName: "artifactsClose"; onClicked: br.close() }
        }

        // search and sort
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 22
            Layout.rightMargin: 22
            Layout.topMargin: 14
            spacing: 8
            Field {
                id: search
                Layout.fillWidth: true
                leftPadding: 32
                rightPadding: 34
                placeholderText: qsTr("Search titles and content")
                Keys.onDownPressed: { br.keyed = true; list.currentIndex = Math.min(rows.count - 1, list.currentIndex + 1) }
                Keys.onUpPressed: { br.keyed = true; list.currentIndex = Math.max(0, list.currentIndex - 1) }
                Keys.onReturnPressed: br.openRow(Math.max(0, list.currentIndex)) // the highlighted row, or the first
                Keys.onEnterPressed: br.openRow(Math.max(0, list.currentIndex))
                Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    x: 11
                    name: "search"
                    size: 15
                    color: search.activeFocus ? Ui.accent : Ui.muted
                }
                Spinner {
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.right: parent.right
                    anchors.rightMargin: 11
                    size: 13
                    running: br.loading && br.loaded
                }
                IconButton {
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.right: parent.right
                    anchors.rightMargin: 3
                    width: 26; height: 26
                    visible: search.text !== "" && !(br.loading && br.loaded)
                    icon: "x"
                    iconSize: 14
                    tint: Ui.muted
                    tip: qsTr("Clear search")
                    onClicked: { search.text = ""; search.forceActiveFocus() }
                }
            }
            Select {
                id: sortBox
                Layout.preferredWidth: 150
                model: br.sorts
                textRole: "label"
                currentIndex: br.sorts.findIndex(s => s.key === br.sortKey)
                onActivated: (i) => {
                    br.sortKey = br.sorts[i].key
                    br.ascending = br.sortKey === "title" // A to Z; dates and sizes newest/largest first
                }
            }
            IconButton {
                icon: br.ascending ? "arrow-up" : "arrow-down"
                tip: br.sortKey === "title" ? (br.ascending ? qsTr("A to Z") : qsTr("Z to A"))
                   : br.sortKey === "size" ? (br.ascending ? qsTr("Smallest first") : qsTr("Largest first"))
                   : (br.ascending ? qsTr("Oldest first") : qsTr("Newest first"))
                onClicked: br.ascending = !br.ascending
            }
        }

        // kinds
        Flow {
            Layout.fillWidth: true
            Layout.leftMargin: 22
            Layout.rightMargin: 22
            Layout.topMargin: 12
            spacing: 6
            Item {
                width: 18; height: 24
                Icon { anchors.verticalCenter: parent.verticalCenter; name: "filter"; size: 13; color: Ui.muted }
            }
            Chip {
                text: qsTr("All  %1").arg(backend.artifacts.length)
                clickable: true
                filled: br.kind === ""
                tint: br.kind === "" ? Ui.accent : Ui.muted
                implicitHeight: 24
                onClicked: br.kind = ""
            }
            Repeater {
                model: br.kinds.filter(k => br.kindCounts[k.key] || br.kind === k.key)
                Chip {
                    required property var modelData
                    readonly property bool on: br.kind === modelData.key
                    text: modelData.label + "  " + (br.kindCounts[modelData.key] || 0)
                    clickable: true
                    filled: on
                    tint: on ? Ui.accent : Ui.muted
                    implicitHeight: 24
                    onClicked: br.kind = on ? "" : modelData.key
                }
            }
        }

        // selection bar: slides open while something is selected
        Item {
            Layout.fillWidth: true
            Layout.topMargin: 10
            Layout.preferredHeight: br.selectedCount > 0 ? 46 : 0
            clip: true
            Behavior on Layout.preferredHeight { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
            Rectangle {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                radius: Math.max(Ui.smallRadius, 6)
                color: Ui.accentSoft
                opacity: br.selectedCount > 0 ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 6
                    spacing: 6
                    Text {
                        textFormat: Text.PlainText
                        text: br.selectedCount === 1 ? qsTr("1 selected") : qsTr("%1 selected").arg(br.selectedCount)
                        color: Ui.strong
                        font.pixelSize: Ui.fontBody
                        font.weight: Font.DemiBold
                    }
                    PrimaryButton {
                        quiet: true; flat: true
                        implicitHeight: 30
                        text: br.selectedCount < rows.count ? qsTr("Select all %1").arg(rows.count) : qsTr("Clear")
                        onClicked: br.selectedCount < rows.count ? br.selectAll() : (br.selected = ({}))
                    }
                    Item { Layout.fillWidth: true }
                    PrimaryButton { quiet: true; flat: true; implicitHeight: 30; text: qsTr("Cancel"); onClicked: br.selected = ({}) }
                    ConfirmButton {
                        id: bulkDelete
                        implicitHeight: 30
                        text: qsTr("Delete")
                        confirmText: qsTr("Delete for good? Click again")
                        busy: br.deleting
                        onConfirmed: br.remove(Object.keys(br.selected))
                        Connections { target: br; function onSelectedChanged() { bulkDelete.armed = false } }
                    }
                }
            }
        }

        // the list, and what shows instead of it
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.topMargin: 6

            ListView {
                id: list
                objectName: "artifactBrowserList"
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                clip: true
                model: rows
                currentIndex: -1
                keyNavigationEnabled: true
                boundsBehavior: Flickable.StopAtBounds
                highlightMoveDuration: Ui.fast
                highlightFollowsCurrentItem: true
                // the keys' row, only while the keys lead (else the hovered row is the lit one)
                highlight: Rectangle {
                    objectName: "artifactBrowserKeyRow"
                    visible: br.keyed
                    color: Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.55)
                    radius: Math.max(Ui.smallRadius, 6)
                }
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                activeFocusOnTab: true
                Keys.onSpacePressed: if (currentIndex >= 0 && currentIndex < rows.count) { br.setSelected(rows.get(currentIndex).aid, !br.selected[rows.get(currentIndex).aid]); br.anchorId = rows.get(currentIndex).aid }
                Keys.onReturnPressed: br.openRow(currentIndex)
                Keys.onEnterPressed: br.openRow(currentIndex) // (the keypad's)
                // (a held key repeats: only a fresh press arms or confirms, deleting is for good)
                Keys.onDeletePressed: (e) => { if (!e.isAutoRepeat && br.selectedCount > 0) bulkDelete.clicked() }
                Keys.onPressed: (e) => {
                    if (e.key === Qt.Key_A && (e.modifiers & Qt.ControlModifier)) { br.selectAll(); e.accepted = true; return }
                    if ([Qt.Key_Up, Qt.Key_Down, Qt.Key_PageUp, Qt.Key_PageDown, Qt.Key_Home, Qt.Key_End].includes(e.key))
                        br.keyed = true // (the list moves its current row itself)
                }
                // the pointer moving over the list hands the light back to the hovered row (a
                // hover the scene re-sends at the same place, as it does while anything
                // animates, doesn't)
                HoverHandler {
                    onPointChanged: {
                        const p = point.scenePosition
                        if (Math.abs(p.x - br.lastPointer.x) + Math.abs(p.y - br.lastPointer.y) < 1) return
                        br.lastPointer = p
                        br.keyed = false
                    }
                }

                add: Transition {
                    NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
                    NumberAnimation { property: "scale"; from: 0.98; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
                }
                remove: Transition {
                    NumberAnimation { property: "opacity"; to: 0; duration: Ui.normal; easing.type: Easing.InCubic }
                    NumberAnimation { property: "scale"; to: 0.98; duration: Ui.normal }
                }
                move: Transition { NumberAnimation { property: "y"; duration: Ui.slow; easing.type: Easing.OutCubic } }
                // displaced rows also finish any add that was cut short (or they'd stay faded)
                displaced: Transition {
                    NumberAnimation { property: "y"; duration: Ui.slow; easing.type: Easing.OutCubic }
                    NumberAnimation { property: "opacity"; to: 1; duration: Ui.normal }
                    NumberAnimation { property: "scale"; to: 1; duration: Ui.normal }
                }

                delegate: Item {
                    id: row
                    objectName: "artifactBrowserRow"
                    required property int index
                    required property string aid
                    required property string title
                    required property string kind
                    required property string snippet
                    required property string thread
                    required property string author
                    required property int version
                    required property int versions
                    required property real bytes
                    required property real updated
                    readonly property bool checked: !!br.selected[aid]
                    readonly property bool hot: rowHover.hovered || checked || armed
                    property bool armed: false
                    width: list.width
                    height: 66

                    Rectangle {
                        objectName: "artifactBrowserRowFill"
                        anchors.fill: parent
                        anchors.topMargin: 2
                        anchors.bottomMargin: 2
                        radius: Math.max(Ui.smallRadius, 6)
                        color: row.checked ? Ui.accentSoft : rowHover.hovered && !br.keyed ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.7) : "transparent"
                        border.color: row.checked ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.35) : "transparent"
                        Behavior on color { ColorAnimation { duration: Ui.fast } }
                        Behavior on border.color { ColorAnimation { duration: Ui.fast } }
                    }
                    HoverHandler { id: rowHover; cursorShape: Qt.PointingHandCursor }
                    // (ReleaseWithinBounds: a default tap would also reach a tap handler at the
                    //  same spot in the Artifacts view under this popup)
                    TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: if (br.inView(row, point)) br.clicked(row.index, point.modifiers) }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 12

                        // checkbox: shows on hover, or while anything is selected
                        Item {
                            implicitWidth: 20; implicitHeight: 20
                            opacity: row.hot || br.selectedCount > 0 ? 1 : 0
                            Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                            Rectangle {
                                anchors.fill: parent
                                radius: Math.max(Ui.smallRadius, 4)
                                color: row.checked ? Ui.accent : "transparent"
                                border.width: row.checked ? 0 : 1.5
                                border.color: boxHover.hovered ? Ui.accent : Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.8)
                                Behavior on color { ColorAnimation { duration: Ui.fast } }
                                CheckMark { anchors.centerIn: parent; shown: row.checked; tint: Ui.accentText }
                            }
                            HoverHandler { id: boxHover; cursorShape: Qt.PointingHandCursor }
                            TapHandler {
                                gesturePolicy: TapHandler.ReleaseWithinBounds
                                onTapped: {
                                    if (!br.inView(row, point)) return
                                    if (row.index < 0 || row.index >= rows.count) return // (being removed)
                                    if (!((point.modifiers & Qt.ShiftModifier) && br.selectRange(row.index))) {
                                        br.setSelected(row.aid, !row.checked)
                                        br.anchorId = row.aid
                                    }
                                    list.currentIndex = row.index
                                    br.keyed = false
                                    list.forceActiveFocus()
                                }
                            }
                        }

                        Rectangle {
                            implicitWidth: 34; implicitHeight: 34
                            radius: Math.max(Ui.smallRadius, 8)
                            color: Ui.accentSoft
                            Icon { anchors.centerIn: parent; name: br.kindIcon(row.kind); size: 17; color: Ui.accent }
                        }

                        Column {
                            Layout.fillWidth: true
                            spacing: 3
                            Text { // (StyledText: highlight() escapes everything but its own marks)
                                textFormat: Text.StyledText
                                width: parent.width
                                text: (Ui.accent, br.highlight(row.title))
                                color: Ui.strong
                                font.pixelSize: Ui.fontBody + 1
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }
                            Text {
                                textFormat: Text.StyledText
                                width: parent.width
                                visible: row.snippet !== ""
                                text: (Ui.accent, br.highlight(row.snippet))
                                color: Ui.muted
                                font.pixelSize: Ui.fontSmall + 1
                                elide: Text.ElideRight
                                maximumLineCount: 1
                            }
                        }

                        Column {
                            Layout.preferredWidth: 230
                            spacing: 3
                            Text {
                                textFormat: Text.PlainText
                                width: parent.width
                                horizontalAlignment: Text.AlignRight
                                text: br.chatName(row.thread)
                                      + (row.author !== "" && row.author !== row.thread ? "  ·  " + qsTr("edited by %1").arg(br.editor(row.author)) : "")
                                color: Ui.text
                                font.pixelSize: Ui.fontSmall + 1
                                elide: Text.ElideLeft
                            }
                            Text {
                                textFormat: Text.PlainText
                                width: parent.width
                                horizontalAlignment: Text.AlignRight
                                text: (br.now, br.ago(row.updated)) + "  ·  " + (row.versions === 1 ? qsTr("1 version") : qsTr("%1 versions").arg(row.versions)) + "  ·  " + br.size(row.bytes)
                                color: Ui.muted
                                font.pixelSize: Ui.fontSmall
                                elide: Text.ElideLeft
                            }
                        }

                        // delete one: the first click asks, the second deletes (for good)
                        Rectangle {
                            id: del
                            implicitHeight: 28
                            implicitWidth: row.armed ? delText.implicitWidth + 22 : 28
                            radius: Math.max(Ui.smallRadius, 5)
                            opacity: row.hot ? 1 : 0
                            color: row.armed ? Ui.bad : delHover.hovered ? Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.16) : "transparent"
                            clip: true
                            Behavior on implicitWidth { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                            Behavior on color { ColorAnimation { duration: Ui.fast } }
                            Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                            Icon {
                                anchors.centerIn: parent
                                name: "trash-2"
                                size: 15
                                opacity: row.armed ? 0 : 1
                                color: delHover.hovered ? Ui.bad : Ui.muted
                                Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                            }
                            Text {
                                id: delText
                                textFormat: Text.PlainText
                                anchors.centerIn: parent
                                text: qsTr("Delete for good?")
                                opacity: row.armed ? 1 : 0
                                color: Ui.bg
                                font.pixelSize: Ui.fontSmall + 1
                                font.weight: Font.DemiBold
                                Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                            }
                            HoverHandler { id: delHover; cursorShape: Qt.PointingHandCursor }
                            TapHandler {
                                gesturePolicy: TapHandler.ReleaseWithinBounds
                                onTapped: {
                                    if (!br.inView(row, point)) return
                                    if (row.armed) { row.armed = false; br.remove([row.aid]) }
                                    else { row.armed = true; disarm.restart() }
                                }
                            }
                            ToolTip.visible: delHover.hovered && !row.armed
                            ToolTip.text: qsTr("Delete")
                            ToolTip.delay: 500
                            Timer { id: disarm; interval: 3500; onTriggered: row.armed = false }
                        }
                    }
                }
            }

            // first load
            Column {
                anchors.centerIn: parent
                spacing: 12
                opacity: br.loading && !br.loaded ? 1 : 0
                visible: opacity > 0
                Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                Spinner { anchors.horizontalCenter: parent.horizontalCenter; size: 20; running: parent.visible }
                Text { textFormat: Text.PlainText; text: qsTr("Loading artifacts…"); color: Ui.muted; font.pixelSize: Ui.fontBody }
            }

            // nothing at all, nothing matching, or an error
            Column {
                anchors.centerIn: parent
                width: Math.min(420, parent.width - 48)
                spacing: 10
                readonly property string state: br.error !== "" && rows.count === 0 ? "error"
                    : !br.loaded || rows.count > 0 ? "" : br.filtered ? "nomatch" : "empty"
                opacity: state !== "" ? 1 : 0
                visible: opacity > 0
                Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 52; height: 52
                    radius: Math.max(Ui.radius, 14)
                    color: parent.state === "error" ? Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.14) : Ui.accentSoft
                    Icon {
                        anchors.centerIn: parent
                        name: parent.parent.state === "nomatch" ? "search" : parent.parent.state === "error" ? "circle-alert" : "file-text"
                        size: 24
                        color: parent.parent.state === "error" ? Ui.bad : Ui.accent
                    }
                }
                Text {
                    textFormat: Text.PlainText
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: parent.state === "empty" ? qsTr("No artifacts yet")
                        : parent.state === "nomatch" ? (br.query ? qsTr("Nothing matches “%1”").arg(br.query) : qsTr("No artifacts of this kind"))
                        : qsTr("Couldn't load the artifacts")
                    color: Ui.strong
                    font.pixelSize: Ui.fontLarge
                    font.weight: Font.DemiBold
                }
                Text {
                    textFormat: Text.PlainText
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: parent.state === "empty" ? qsTr("Agents create them for plans, specs, reports and diagrams. Ask for one in the chat, e.g. “write the plan as an artifact”.")
                        : parent.state === "nomatch" ? qsTr("Search looks in titles and in the text of each artifact's latest version.")
                        : br.error
                    color: Ui.muted
                    font.pixelSize: Ui.fontBody
                }
                PrimaryButton {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: parent.state === "nomatch" || parent.state === "error"
                    quiet: true
                    text: parent.state === "error" ? qsTr("Try again") : qsTr("Clear search and filters")
                    onClicked: {
                        if (parent.state === "error") { br.reload(); return }
                        search.text = ""
                        br.kind = ""
                        search.forceActiveFocus()
                    }
                }
            }
        }

        // footer: what just happened, or how it works
        Rectangle { Layout.fillWidth: true; height: 1; color: Ui.line }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 22
            Layout.rightMargin: 22
            Layout.preferredHeight: 40
            spacing: 8
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: br.notice !== "" ? br.notice
                    : rows.count >= br.pageSize ? qsTr("Showing the first %1; search to narrow it down.").arg(br.pageSize)
                    : qsTr("Click to open  ·  Ctrl or Shift-click to select  ·  Delete removes the selection, for good")
                color: br.notice !== "" ? (br.noticeBad ? Ui.bad : Ui.ok) : Ui.muted
                font.pixelSize: Ui.fontSmall
                Behavior on color { ColorAnimation { duration: Ui.normal } }
            }
            Text {
                textFormat: Text.PlainText
                visible: br.loaded && br.filtered && rows.count > 0
                text: rows.count === 1 ? qsTr("1 match") : qsTr("%1 matches").arg(rows.count)
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
            }
        }
    }
}
