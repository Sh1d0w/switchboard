import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Pick a repository from a connected account, or enter any git URL. The picker stays open:
// a tap toggles a repository in the project, so several can be added in one session.
Popup {
    id: picker
    signal picked(string name, string url, string conn)
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    anchors.centerIn: Overlay.overlay
    width: 780
    height: 528
    modal: true
    focus: true // (Esc reaches it at once)
    padding: 0
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.4) }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
        NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
    background: Rectangle { color: Ui.raised; radius: Math.max(Ui.radius, 12); border.color: Ui.line }

    property string source: ""   // connection id, or "" for a plain URL
    property bool sourceChosen: false // the user picked a source: it is kept, not re-picked
    property var repos: []
    // the urls already in the project, normalized: their rows show a green check
    property var addedUrls: []
    // one shape per repository: scheme, host and remote path lowercased, no trailing "/.git"
    function normUrl(u) {
        let s = String(u || "").trim()
        if (!s) return ""
        const m = s.match(/^([a-z][a-z0-9+.-]*):\/\/([^/]+)(.*)$/i)
        if (m) s = m[1].toLowerCase() + "://" + m[2].toLowerCase()
                   + m[3].toLowerCase().replace(/\/+$/, "").replace(/\.git$/i, "")
        else s = s.replace(/\/+$/, "").replace(/\.git$/i, "")
        return s
    }
    readonly property var normAddedUrls: addedUrls.map(u => normUrl(u))
    property bool loading: false
    property string err: ""
    property int seq: 0 // only the newest request may update the list

    // The connections as the source list shows them, every one (those that don't work are
    // dimmed). Reassigned only when one of them changes as shown: the backend reloads the
    // connections on every connection event, and a new array would rebuild the rows (and lose
    // the list's scroll) under the user.
    property var sources: []
    function sourceKey(c) {
        return [c.id, c.kind, c.name || "", c.account || "", !!c.ready, c.expiry || "", c.expires || 0].join("\n")
    }
    function syncSources() {
        const next = backend.connections
        if (next.length !== sources.length || next.some((c, i) => sourceKey(c) !== sourceKey(sources[i])))
            sources = next
    }
    // a connection that can list its repositories: working, its token not expired (the same
    // test as Settings → Connections → Git hosts)
    function isUsable(c) { return !!c && !!c.ready && Ui.tokenExpiry(c).state !== "expired" }
    readonly property int usableCount: sources.filter(c => isUsable(c)).length
    // the source list's side: the help text names it (right to left it is on the right)
    readonly property bool sourcesOnRight: leftCol.x > picker.width / 2

    // how many repositories each connection holds; -1 while loading or failed. Asked once per
    // open (a failed one again on the next open); the shown connection's comes from its list.
    property var repoCounts: ({})
    function setCount(id, n) {
        const m = Object.assign({}, repoCounts)
        m[id] = n
        repoCounts = m
    }
    function loadCounts() {
        for (const c of sources) {
            if (!isUsable(c) || c.id === source || repoCounts[c.id] !== undefined) continue
            setCount(c.id, -1) // claimed now: not asked twice while it is on the way
            backend.request("GET", "/connections/" + c.id + "/repos", null, (e, r) => picker.setCount(c.id, e ? -1 : (r || []).length))
        }
    }

    // the source to show: the user's pick while it still works, otherwise the first working
    // connection, or the URL form when there is none
    function defaultSource() {
        const ready = sources.filter(c => isUsable(c))
        if (sourceChosen && (source === "" || ready.some(c => c.id === source))) return source
        return ready.length ? ready[0].id : ""
    }
    // a connection event: the list is reloaded only when the source itself changes
    function pickDefault() {
        const next = defaultSource()
        if (next === source) return
        source = next
        load()
    }
    // a source row or the URL pill: the list loads, and the keyboard goes to the right column
    function choose(id) {
        sourceChosen = true
        if (source !== id) {
            source = id
            load()
        }
        Qt.callLater(picker.focusField)
    }
    // the search when a connection is shown, the URL field otherwise
    function focusField() {
        if (source !== "") search.forceActiveFocus()
        else urlField.forceActiveFocus()
    }
    onSourceChanged: if (picker.opened) Qt.callLater(picker.focusField)
    onOpened: {
        search.text = ""; urlField.text = ""; nameField.text = ""
        sourceChosen = false; repoCounts = ({})
        syncSources()
        source = defaultSource()
        load() // (once on open, whatever the source was last time: the query was reset)
        loadCounts(); backend.loadConnections()
        // the search is focused on open, so typing filters and ↑/↓/Enter drive the list at once
        focusField()
    }
    onClosed: debounce.stop()
    Component.onCompleted: syncSources()
    Connections {
        target: backend
        function onConnectionsChanged() {
            picker.syncSources()
            if (picker.opened) { picker.pickDefault(); picker.loadCounts() }
        }
    }
    function load() {
        debounce.stop()
        const my = ++seq
        cursor = -1 // a filtered list is a different list: the old index must not highlight a row
        repos = []
        err = ""
        loading = source !== ""
        if (!source) return
        const conn = source, q = search.text.trim()
        backend.request("GET", "/connections/" + conn + "/repos?q=" + encodeURIComponent(q), null, (e, r) => {
            // the whole list is the connection's count, whichever list is shown by now
            // (an error's answer is the server's {"error": …}, not a list: it must not stand in for one)
            // (r is array-like, not an Array: a list from C++ fails Array.isArray, an error's map has no length)
            const list = !e && r && typeof r.length === "number" ? r : []
            if (!e && q === "") picker.setCount(conn, list.length)
            if (my !== picker.seq) return
            loading = false
            err = e || ""
            repos = list
        })
    }
    Timer { id: debounce; interval: 300; onTriggered: picker.load() }

    // ↑/↓ move the row cursor, Enter adds the highlighted one
    property int cursor: -1
    function moveCursor(d) {
        if (repos.length === 0) return
        // the first ↓ (from -1) lands on the first row, the first ↑ on the last
        if (cursor < 0 && d < 0) cursor = repos.length
        cursor = Math.min(repos.length - 1, Math.max(0, cursor + d))
        list.positionViewAtIndex(cursor, ListView.Contain)
    }
    function activateCursor() {
        // a query still waiting or on its way: the rows shown are the old query's
        if (debounce.running || loading) return
        if (cursor < 0 || cursor >= repos.length) return
        const r = repos[cursor]
        picker.picked(r.name, r.url, picker.source)
    }

    // the name a plain URL gives its repository: the last part of the path without ".git"
    // ("https://github.com/o/r/" is "r"; a bare host is its name), or the URL itself
    function nameFromUrl(u) {
        const t = String(u || "").trim()
        const parts = t.split(/[\/:]/).map(p => p.replace(/\.git$/i, "")).filter(p => p !== "")
        return parts.length ? parts[parts.length - 1] : t
    }
    // the plain-URL form's Add (the button, or Enter in either field)
    function addUrl() {
        const u = urlField.text.trim()
        if (!u) return
        // already in the project: no-op — keep what's typed (the hint shows why)
        const nu = normUrl(u)
        if (nu && normAddedUrls.indexOf(nu) >= 0) return
        picker.picked(nameField.text.trim() || nameFromUrl(u), u, "")
        urlField.text = ""; nameField.text = ""
        urlField.forceActiveFocus()
    }

    contentItem: Item {
        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 18
                Layout.rightMargin: 60
                Layout.topMargin: 16
                Text {
                    textFormat: Text.PlainText
                    text: qsTr("Add a repository")
                    color: Ui.strong
                    font.pixelSize: Ui.fontLarge + 1
                    font.weight: Font.DemiBold
                }
                Item { Layout.fillWidth: true }
            }
            Item { Layout.preferredHeight: 10 }

            // 1fr/3fr columns with a 16 px gap (the user's call); anchored — a RowLayout
            // re-splits the leftover space when the right column's implicit width changes
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                ColumnLayout {
                    id: leftCol
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.left: parent.left
                    anchors.leftMargin: 16
                    width: 183
                    spacing: 4
                    Text {
                        textFormat: Text.PlainText
                        Layout.topMargin: 16
                        text: qsTr("Where from")
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall + 1
                        font.weight: Font.DemiBold
                    }
                    Item { Layout.preferredHeight: 4 }
                    ListView {
                        id: accounts
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        model: picker.sources
                        // in the 16 px of air beside the rows
                        ScrollBar.vertical: ScrollBar {}
                        delegate: Item {
                            id: srcCell
                            required property var modelData
                            width: accounts.width
                            height: srcRow.height
                            RepoSourceRow {
                                id: srcRow
                                modelData: srcCell.modelData
                                // 16 px of air before the divider (canvas v12); anchored, so it
                                // stays on the divider's side right to left
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.rightMargin: 16
                                usable: picker.isUsable(srcCell.modelData)
                                repoCount: picker.repoCounts[srcCell.modelData.id] !== undefined ? picker.repoCounts[srcCell.modelData.id] : -1
                                selected: picker.source === srcCell.modelData.id
                                onClicked: picker.choose(srcCell.modelData.id)
                            }
                        }
                    }
                    // the bottom strip: 46 px, flush with the modal's inner bottom; the pill
                    // is centred in it, on the footer's line
                    Item {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 46
                        RepoSourceRow {
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.left: parent.left
                            anchors.right: parent.right
                            // the rows' right inset: the pill spans the rows' width (spec v14)
                            anchors.rightMargin: 16
                            height: 34
                            compact: true
                            connLabel: qsTr("Add from URL")
                            subLabel: ""
                            modelData: ({ id: "", kind: "", account: "", name: "", ready: true })
                            selected: picker.source === ""
                            onClicked: picker.choose("")
                        }
                    }
                }

                ColumnLayout {
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.left: leftCol.right
                    anchors.leftMargin: 16
                    anchors.right: parent.right
                    anchors.rightMargin: 16
                    spacing: 10

                    Field {
                        id: search
                        objectName: "repoSearch"
                        visible: picker.source !== ""
                        Layout.fillWidth: true
                        // no side margins: the field's edges line up with the rows'
                        Layout.topMargin: 16
                        // the icon's room on both sides: it is anchored to the start, which is
                        // the right right to left
                        leftPadding: 32
                        rightPadding: 32
                        placeholderText: qsTr("Search repositories")
                        Icon { anchors.left: parent.left; anchors.leftMargin: 11; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 14; color: search.activeFocus ? Ui.accent : Ui.muted }
                        // the rows shown are the old query's until the new list comes: no cursor on them
                        onTextEdited: { picker.cursor = -1; debounce.restart() }
                        Keys.onUpPressed: picker.moveCursor(-1)
                        Keys.onDownPressed: picker.moveCursor(1)
                        Keys.onReturnPressed: picker.activateCursor()
                        Keys.onEnterPressed: picker.activateCursor()
                    }

                    ListView {
                        id: list
                        objectName: "repoList"
                        visible: picker.source !== ""
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        model: picker.repos
                        ScrollBar.vertical: ScrollBar {}
                        // scroll positioning follows the cursor; the row tint reads it directly
                        currentIndex: picker.cursor
                        delegate: Rectangle {
                            required property var modelData
                            objectName: "repoRow"
                            width: ListView.view.width
                            height: 52
                            // the tint reads the picker's cursor, not the list's currentIndex:
                            // a model reset parks currentIndex on 0 and would tint a row
                            // nobody selected
                            readonly property bool keyboardRow: picker.cursor >= 0 && picker.cursor < picker.repos.length
                                    && picker.repos[picker.cursor].url === modelData.url
                            color: rHover.hovered || keyboardRow ? Qt.tint(Ui.raised, Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.85)) : "transparent"
                            Behavior on color { ColorAnimation { duration: Ui.fast } }
                            readonly property bool added: picker.normAddedUrls.indexOf(picker.normUrl(modelData.url)) >= 0
                            Column {
                                id: repoText
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.left: parent.left
                                anchors.leftMargin: 16
                                anchors.right: parent.right
                                // clear of the + or the check (16 px, 16 px from the edge), with
                                // 12 px of air before it
                                anchors.rightMargin: 44
                                spacing: 2
                                Row {
                                    spacing: 6
                                    Text {
                                        objectName: "repoName"
                                        textFormat: Text.PlainText
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: Math.min(implicitWidth, repoText.width - (lockIcon.visible ? lockIcon.width + 6 : 0))
                                        elide: Text.ElideRight
                                        text: modelData.full_name || ""
                                        color: Ui.strong
                                        font.pixelSize: Ui.fontBody
                                    }
                                    Icon { id: lockIcon; anchors.verticalCenter: parent.verticalCenter; visible: !!modelData.private; name: "lock"; size: 14; color: Ui.muted }
                                }
                                Text { textFormat: Text.PlainText; width: parent.width; text: modelData.description || ""; color: Ui.muted; font.pixelSize: Ui.fontSmall; elide: Text.ElideRight; visible: text !== "" }
                            }
                            // the quiet + of a row not added yet
                            Icon {
                                visible: !added
                                opacity: rHover.hovered || keyboardRow ? 1 : 0
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.right: parent.right
                                anchors.rightMargin: 16
                                name: "plus"; size: 16; color: Ui.muted
                                Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                            }
                            Icon {
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.right: parent.right
                                anchors.rightMargin: 16
                                visible: added
                                objectName: "addedCheck"
                                name: "check"
                                size: 16
                                color: Ui.ok
                            }
                            HoverHandler { id: rHover; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: picker.picked(modelData.name, modelData.url, picker.source) }
                        }
                        Spinner { anchors.centerIn: parent; running: picker.loading; size: 20 }
                        Text {
                            textFormat: Text.PlainText
                            anchors.centerIn: parent
                            width: parent.width - 60
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            visible: !picker.loading && picker.repos.length === 0
                            text: picker.err || qsTr("No repositories found.")
                            color: picker.err ? Ui.bad : Ui.muted
                            font.pixelSize: Ui.fontSmall + 1
                        }
                    }

                    ColumnLayout {
                        visible: picker.source === ""
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.leftMargin: 16
                        Layout.rightMargin: 16
                        Layout.topMargin: 16
                        spacing: 8
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            // the forms the server accepts: switchboard-core: docs/site/reference/features.md (GIT-006)
                            text: qsTr("An https:// or ssh:// address, or user@host:path, on a public host or one of your private git hosts, or a path inside a local repository folder (Settings → Connections → Repositories). It's cloned without this computer's SSH keys or saved passwords.")
                                  + " " + (picker.usableCount === 0 ? qsTr("For private repositories, connect GitHub or GitLab in Settings.")
                                           : picker.sourcesOnRight ? qsTr("Pick private repositories from a connection on the right.")
                                           : qsTr("Pick private repositories from a connection on the left."))
                            color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
                        }
                        Field {
                            id: urlField
                            objectName: "urlField"
                            Layout.fillWidth: true
                            placeholderText: "https://github.com/owner/repo.git"
                            // typing an address keeps the form: connections loading late don't replace it
                            onTextEdited: picker.sourceChosen = true
                            onAccepted: picker.addUrl()
                        }
                        Text {
                            id: duplicateHint
                            objectName: "duplicateHint"
                            textFormat: Text.PlainText
                            // typed duplicate of an existing row: a hint, not a silent no-op
                            visible: urlField.text.trim() !== "" && normAddedUrls.indexOf(normUrl(urlField.text.trim())) >= 0
                            Layout.leftMargin: 18
                            text: qsTr("This repository is already in the project.")
                            color: Ui.muted; font.pixelSize: Ui.fontSmall
                        }
                        Field { id: nameField; objectName: "nameField"; Layout.fillWidth: true; placeholderText: qsTr("Name (optional)"); onAccepted: picker.addUrl() }
                        Item { Layout.fillHeight: true }
                    }

                    // footer: an invisible 46 px strip so the Add button keeps the pill's line
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 46
                        color: "transparent"
                        PrimaryButton {
                            objectName: "urlAdd"
                            visible: picker.source === ""
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.right: parent.right
                            anchors.rightMargin: 16
                            text: qsTr("Add")
                            enabled: urlField.text.trim() !== ""
                            onClicked: picker.addUrl()
                        }
                    }
                }

                // 1 px vertical divider between the columns (canvas v13): the modal's full
                // height (it reaches up past the header), centred in the gutter with 16 px of
                // air each side; anchored, so right to left it follows the column
                Rectangle {
                    anchors.left: leftCol.right
                    anchors.top: parent.top
                    anchors.topMargin: -parent.y
                    anchors.bottom: parent.bottom
                    width: 1
                    color: Ui.line
                }
            }
        }
    }

    // one source row: an account, or the pinned "Add from URL" (compact: icon + label pill).
    // Tab reaches it (a ring shows where), and Enter or Space picks it.
    component RepoSourceRow: Rectangle {
        id: row
        objectName: "sourceRow"
        required property var modelData
        property bool selected: false
        property bool compact: false
        // a connection that doesn't work (expired, refused): dimmed, says where to fix it,
        // and can't be picked
        property bool usable: true
        property int repoCount: -1 // the connection's repositories; -1 while not known
        signal clicked()
        function activate() { if (row.usable) row.clicked() }
        // the name alone; rows from before names fall back to the kind's name
        property string connLabel: (modelData.name || "").trim() || Ui.connKindName(modelData.kind)
        property string subWho: modelData.account ? "@" + modelData.account : ""
        property string subLabel: !row.usable ? qsTr("Reconnect it in Settings → Connections → Git hosts.")
                                  : [subWho, row.repoCount >= 0 ? qsTr("%n repo(s)", "", row.repoCount) : ""].filter(x => x).join(" · ")
        // the same lights as Settings → Connections → Git hosts
        readonly property color lamp: Ui.tokenExpiry(modelData).state === "expired" ? Ui.bad
                                      : Ui.tokenExpiry(modelData).state === "soon" || !modelData.ready ? Ui.warn : Ui.ok
        // 5 px of vertical padding around the content (the user's "padding too big"); a
        // reconnect line takes more
        height: row.usable ? 43 : Math.max(43, rowLine.implicitHeight + 10)
        radius: Math.max(Ui.smallRadius, 8)
        opacity: row.usable ? 1 : 0.55
        color: row.selected ? Ui.accentSoft : aHover.hovered && row.usable ? Qt.tint(Ui.raised, Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.6)) : "transparent"
        border.color: row.activeFocus ? Ui.accent : row.selected ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.6) : "transparent"
        border.width: 1
        Behavior on color { ColorAnimation { duration: Ui.fast } }
        activeFocusOnTab: row.usable
        Keys.onReturnPressed: row.activate()
        Keys.onEnterPressed: row.activate()
        Keys.onSpacePressed: row.activate()
        Accessible.role: Accessible.Button
        Accessible.name: row.connLabel
        Accessible.description: row.subLabel
        Accessible.focusable: row.usable
        Accessible.onPressAction: row.activate()
        Row {
            id: rowLine
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
            anchors.leftMargin: 8
            anchors.right: parent.right
            anchors.rightMargin: 8
            spacing: 8
            IconTile {
                visible: !row.compact
                anchors.verticalCenter: parent.verticalCenter
                size: 30
                icon: row.modelData.kind === "github" ? "git-pull-request" : row.modelData.kind === "gitlab" ? "git-merge" : "link"
                tint: row.selected ? Ui.accent : row.modelData.kind === "gitlab" ? "#fc6d26" : Ui.text
                status: row.lamp
            }
            Icon {
                visible: row.compact
                anchors.verticalCenter: parent.verticalCenter
                name: "link"; size: 18
                color: row.selected ? Ui.accent : Ui.muted
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - (row.compact ? 26 : 38) // the icon (18 or 30) and the 8 px spacing
                spacing: 1
                Text {
                    objectName: "connLabel"
                    textFormat: Text.PlainText
                    width: parent.width
                    elide: Text.ElideRight
                    text: row.connLabel
                    color: row.selected ? Ui.accent : Ui.strong
                    font.pixelSize: Ui.fontBody
                    font.weight: Font.DemiBold
                }
                Text {
                    objectName: "sourceSub"
                    textFormat: Text.PlainText
                    width: parent.width
                    // one line with an ellipsis safety; the reconnect line wraps
                    wrapMode: row.usable ? Text.NoWrap : Text.Wrap
                    maximumLineCount: row.usable ? 1 : 4
                    elide: Text.ElideRight
                    visible: text !== ""
                    // when the joined line doesn't fit, the count is dropped rather than
                    // elided right after the separator
                    text: row.usable && subFit.implicitWidth > parent.width ? row.subWho : row.subLabel
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                }
            }
        }
        // measures the joined sub-line at the column's font: the fit test above
        Text {
            id: subFit
            visible: false
            text: row.subLabel
            font.pixelSize: Ui.fontSmall
        }
        HoverHandler { id: aHover; cursorShape: row.usable ? Qt.PointingHandCursor : Qt.ArrowCursor }
        TapHandler { onTapped: row.activate() }
    }

    // corner close: the shared CloseButton (the accent wash is its only feedback), its hit
    // area the corner's 40 px
    CloseButton {
        id: pickerClose
        objectName: "pickerClose"
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.topMargin: 12
        anchors.rightMargin: 12
        width: 40
        height: 40
        onClicked: picker.close()
    }
}
