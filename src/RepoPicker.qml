import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Pick a repository from a connected GitHub/GitLab account, or enter any git URL.
// Two columns (artboard B/D/E of the design canvas): the sources on the left — one rich row
// per ready connection, with the same status lights as Settings → Git, "Add from URL" pinned
// at the bottom — and the repositories on the right. The picker stays open: a tap toggles a
// repository in the project (the parent decides), so the filter stays put and several
// repositories matching it can be added in one session. A row whose URL is already in the
// project shows a green check and is removed by the same tap.
Popup {
    id: picker
    signal picked(string name, string url, string conn)
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    anchors.centerIn: Overlay.overlay
    width: 780
    height: 528
    modal: true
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
    // One shape for the same repository (the parent normalizes the project's rows with the same formula):
    // lowercase scheme, host and (remote URLs only) path — those are case-insensitive on
    // GitHub/GitLab — no trailing slash, no trailing ".git". Local paths keep their case.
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

    // How many repositories a connection has (Settings → Git counts them the same way, from the
    // same endpoint); -1 while on the way or failed: the row then shows just the handle.
    property var repoCounts: ({})
    function loadCounts() {
        for (const c of backend.connections) {
            if (!c.ready || repoCounts[c.id] !== undefined) continue
            const m = Object.assign({}, repoCounts)
            m[c.id] = -1 // claimed now: not asked twice while it is on the way
            repoCounts = m
            backend.request("GET", "/connections/" + c.id + "/repos", null, (e, r) => {
                const again = Object.assign({}, repoCounts)
                again[c.id] = e ? -1 : (r || []).length
                repoCounts = again
            })
        }
    }
    function countWord(id) {
        const n = repoCounts[id]
        if (n === undefined || n < 0) return ""
        // the short form, as on mobile (design canvas v2): the account sub-line is one line
        return n === 1 ? qsTr("1 repo") : qsTr("%1 repos").arg(n)
    }

    function pickDefault() {
        const ready = backend.connections.filter(c => c.ready)
        if (picker.sourceChosen) {
            // the user picked a source: kept as it is; only a vanished connection falls back
            if (source !== "" && ready.every(c => c.id !== source)) {
                source = ready.length ? ready[0].id : ""
                load()
            }
            return
        }
        source = ready.length ? ready[0].id : ""
        load()
    }
    onOpened: {
        search.text = ""; sourceChosen = false; repoCounts = ({})
        pickDefault(); loadCounts(); backend.loadConnections()
        // the search is focused on open, so typing filters and ↑/↓/Enter drive the list at once
        search.forceActiveFocus()
    }
    Connections {
        target: backend
        function onConnectionsChanged() { if (picker.opened) { picker.pickDefault(); picker.loadCounts() } }
    }
    function load() {
        const my = ++seq
        repos = []
        err = ""
        loading = source !== ""
        if (!source) return
        backend.request("GET", "/connections/" + source + "/repos?q=" + encodeURIComponent(search.text.trim()), null, (e, r) => {
            if (my !== picker.seq) return
            loading = false
            err = e || ""
            repos = r || []
        })
    }
    Timer { id: debounce; interval: 300; onTriggered: picker.load() }

    // The keyboard: ↑/↓ move through the repository rows (the search keeps focus), Enter adds
    // the highlighted one.
    property int cursor: -1
    function moveCursor(d) {
        if (repos.length === 0) return
        // the first ↓ (from -1) lands on the first row, the first ↑ on the last
        if (cursor < 0 && d < 0) cursor = repos.length
        cursor = Math.min(repos.length - 1, Math.max(0, cursor + d))
        list.positionViewAtIndex(cursor, ListView.Contain)
    }
    function activateCursor() {
        if (cursor < 0 || cursor >= repos.length) return
        const r = repos[cursor]
        picker.picked(r.name, r.url, picker.source)
    }

    contentItem: Item {
        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // title bar, as in the single-column picker before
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

            // The columns are a 1fr/3fr grid with a 16 px gap (design canvas v2, the user's
            // call 2026-12-11): no rule between them, the gap is the separation. Anchored, not
            // a RowLayout: a RowLayout re-splits the leftover space between the columns
            // whenever the right one's implicit width changes (URL mode's help text), and the
            // narrow column drifts off its share.
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                // ---- left: where from ----
                ColumnLayout {
                    id: leftCol
                    // 1fr of the grid: (780 − 2 × 16 padding − 16 gap) / 4 = 183; the right takes 3fr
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
                        model: backend.connections.filter(c => c.ready)
                        delegate: RepoSourceRow {
                            width: accounts.width
                            selected: picker.source === modelData.id
                            onClicked: {
                                picker.sourceChosen = true
                                picker.source = modelData.id
                                picker.cursor = -1
                                picker.load()
                            }
                        }
                    }
                    // the bottom band (design canvas v3): a 1 px line over a 45 px slot, 46 px
                    // together, pinned to the modal bottom — the right column's footer strip is
                    // the same 46 px, so the two read as one aligned baseline row. The list
                    // above scrolls. Inside the slot the "Add from URL" action sits as a
                    // compact pill, centred and inset (the user's call 2026-12-11, after v3: a
                    // full-slot box read as too large, and its border landed on the divider and
                    // on the modal's own edge)
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.leftMargin: 8
                            Layout.rightMargin: 8
                            Layout.preferredHeight: 1
                            color: Ui.line
                        }
                        Item {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 45
                            RepoSourceRow {
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.left: parent.left
                                anchors.leftMargin: 8
                                anchors.right: parent.right
                                anchors.rightMargin: 8
                                height: 34
                                compact: true
                                // a single-line action strip: the label alone; the scheme help
                                // text belongs to the URL-entry state (artboard D4)
                                subLabel: ""
                                modelData: ({ id: "", kind: "url", account: "", name: "" })
                                selected: picker.source === ""
                                onClicked: {
                                    picker.sourceChosen = true
                                    picker.source = ""
                                    picker.cursor = -1
                                    picker.load()
                                }
                            }
                        }
                    }
                }

                // ---- right: the repositories, or the URL form ----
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
                        Layout.leftMargin: 16
                        Layout.rightMargin: 16
                        Layout.topMargin: 16
                        leftPadding: 32
                        placeholderText: qsTr("Search repositories")
                        Icon { x: 11; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 14; color: search.activeFocus ? Ui.accent : Ui.muted }
                        onTextEdited: debounce.restart()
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
                        // the highlight follows the picker's cursor (↑/↓ from the search move it too);
                        // the list's own currentIndex does not feed back: QQuickItemView starts a list at
                        // 0 when rows arrive, and that is not a highlight. Hover lights a row on its own.
                        currentIndex: picker.cursor
                        delegate: Rectangle {
                            required property var modelData
                            objectName: "repoRow"
                            width: ListView.view.width
                            height: 52
                            color: rHover.hovered || ListView.isCurrentItem ? Qt.tint(Ui.raised, Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.85)) : "transparent"
                            Behavior on color { ColorAnimation { duration: Ui.fast } }
                            readonly property bool added: picker.normAddedUrls.indexOf(picker.normUrl(modelData.url)) >= 0
                            Column {
                                anchors.verticalCenter: parent.verticalCenter
                                x: 16
                                width: parent.width - 32
                                spacing: 2
                                Row {
                                    spacing: 6
                                    Text { textFormat: Text.PlainText; anchors.verticalCenter: parent.verticalCenter; text: modelData.full_name; color: Ui.strong; font.pixelSize: Ui.fontBody }
                                    Icon { anchors.verticalCenter: parent.verticalCenter; visible: modelData.private; name: "lock"; size: 14; color: Ui.muted }
                                }
                                Text { textFormat: Text.PlainText; width: parent.width; text: modelData.description || ""; color: Ui.muted; font.pixelSize: Ui.fontSmall; elide: Text.ElideRight; visible: text !== "" }
                            }
                            // the quiet + of a row not added yet (hover or highlight shows it; the added
                            // rows carry their green check beside the name, as before)
                            Icon {
                                visible: !added
                                opacity: rHover.hovered || ListView.isCurrentItem ? 1 : 0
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

                    // the plain-URL form (artboard D)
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
                            text: qsTr("An https:// or ssh:// address on a public host or one of your private git hosts, or a path inside a local repository folder (Settings → Connections → Repositories). It's cloned without this computer's SSH keys or saved passwords.")
                                  + " " + (backend.connections.length === 0 ? qsTr("For private repositories, connect GitHub or GitLab in Settings.")
                                                                           : qsTr("Pick private repositories from a connection above."))
                            color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
                        }
                        Field { id: urlField; objectName: "urlField"; Layout.fillWidth: true; placeholderText: "https://github.com/owner/repo.git" }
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
                        Field { id: nameField; objectName: "nameField"; Layout.fillWidth: true; placeholderText: qsTr("Name (optional)") }
                        Item { Layout.fillHeight: true }
                    }

                    // the footer: the hint in list mode, the Add button in URL mode (artboard D).
                    // 46 px border-box (design canvas v3): the left column's bottom band is the same
                    // height, so the two strips' top edges coincide at the modal bottom
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 46
                        color: "transparent"
                        Text {
                            textFormat: Text.PlainText
                            visible: picker.source !== ""
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.left: parent.left
                            anchors.leftMargin: 16
                            width: parent.width - 32
                            elide: Text.ElideRight
                            text: qsTr("Click a repository to add it — click again to remove.")
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall + 1
                        }
                        PrimaryButton {
                            objectName: "urlAdd"
                            visible: picker.source === ""
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.right: parent.right
                            anchors.rightMargin: 16
                            text: qsTr("Add")
                            enabled: urlField.text.trim() !== ""
                            onClicked: {
                                const u = urlField.text.trim()
                                if (!u) return
                                // already in the project: no-op — keep what's typed (the hint shows why)
                                const nu = normUrl(u)
                                if (nu && normAddedUrls.indexOf(nu) >= 0) return
                                picker.picked(nameField.text.trim() || u.split(/[/:]/).pop().replace(/\.git$/, ""), u, "")
                                urlField.text = ""; nameField.text = ""
                            }
                        }
                    }
                }
            }
        }
    }

    // one source row of the left column: an account, or the pinned "Add from URL".
    // `compact` is the pinned action's anatomy: a plain icon and no sub-line, drawn as a
    // pill inside the band's slot (the user's call 2026-12-11, after canvas v3)
    component RepoSourceRow: Rectangle {
        id: row
        objectName: "sourceRow"
        required property var modelData
        property bool selected: false
        property bool compact: false
        signal clicked()
        // the name alone (artboard B): the handle is always on the sub-line, so the title never
        // repeats it; rows from before names fall back to the kind's name
        property string connLabel: modelData.kind === "url" ? qsTr("Add from URL")
                                    : (modelData.name || "").trim() || Ui.connKindName(modelData.kind)
        property string subLabel: {
            if (modelData.kind === "url") return qsTr("Any https:// or ssh:// address")
            const who = modelData.account ? "@" + modelData.account : ""
            const n = picker.countWord(modelData.id)
            return [who, n].filter(x => x).join(" · ")
        }
        // the same lights as Settings → Git: amber while the token expires soon, red once it has,
        // grey while the connection is not ready
        readonly property color lamp: modelData.kind === "url" ? "transparent"
                                      : Ui.tokenExpiry(modelData).state === "expired" ? Ui.bad
                                      : Ui.tokenExpiry(modelData).state === "soon" || !modelData.ready ? Ui.warn : Ui.ok
        height: 56
        radius: Math.max(Ui.smallRadius, 8)
        color: row.selected ? Ui.accentSoft : aHover.hovered ? Qt.tint(Ui.raised, Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.6)) : "transparent"
        border.color: row.selected ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.6) : "transparent"
        border.width: 1
        Behavior on color { ColorAnimation { duration: Ui.fast } }
        Row {
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
            anchors.leftMargin: 8
            anchors.right: parent.right
            anchors.rightMargin: 8
            spacing: 8
            IconTile {
                visible: !row.compact
                anchors.verticalCenter: parent.verticalCenter
                size: 30 // the narrow column (design canvas v2): a 30 px tile, 15 px icon
                icon: row.modelData.kind === "github" ? "git-pull-request" : row.modelData.kind === "gitlab" ? "git-merge" : "link"
                tint: row.selected ? Ui.accent : row.modelData.kind === "url" ? Ui.muted : Ui.text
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
                width: parent.width - (row.compact ? 42 : 54) // 8 + icon (30 or 18) + 8 spacing + 8 right padding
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
                    textFormat: Text.PlainText
                    width: parent.width
                    // the account sub-line is one line in the short form ("@handle · N repos",
                    // as on mobile) with an ellipsis for safety; the URL row's helper wraps to
                    // two lines instead of truncating (design canvas v2)
                    wrapMode: row.modelData.kind === "url" ? Text.Wrap : Text.NoWrap
                    maximumLineCount: row.modelData.kind === "url" ? 2 : 1
                    elide: Text.ElideRight
                    visible: text !== ""
                    text: row.subLabel
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                }
            }
        }
        HoverHandler { id: aHover; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: row.clicked() }
    }

    // corner close: anchored to the modal itself, over the layout's top-right corner, kept from
    // the single-column picker. The wash uses the accent tint — a plain Ui.selection wash is
    // indistinguishable from the modal's own background.
    Item {
        id: pickerClose
        objectName: "pickerClose"
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.topMargin: 12
        anchors.rightMargin: 12
        width: 40
        height: 40
        readonly property bool closeHovered: hover.hovered
        Rectangle {
            objectName: "pickerCloseWash"
            anchors.fill: parent
            radius: Ui.smallRadius
            color: hover.hovered ? Ui.accentSoft : "transparent"
            Behavior on color { ColorAnimation { duration: Ui.fast } }
        }
        Icon {
            objectName: "pickerCloseIcon"
            anchors.centerIn: parent
            name: "x"
            size: 18
            color: hover.hovered ? Ui.strong : Ui.text
        }
        HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
        TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: picker.close() }
    }
}