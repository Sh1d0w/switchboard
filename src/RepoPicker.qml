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

    // how many repositories each connection holds; -1 while loading or failed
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
        cursor = -1 // a filtered list is a different list: the old index must not highlight a row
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
        if (cursor < 0 || cursor >= repos.length) return
        const r = repos[cursor]
        picker.picked(r.name, r.url, picker.source)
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
                        model: backend.connections.filter(c => c.ready)
                        delegate: RepoSourceRow {
                            // 16 px of air left of the divider (canvas v12); the row's
                            // left edge and the column's other edges do not move
                            width: accounts.width - 16
                            selected: picker.source === modelData.id
                            onClicked: {
                                picker.sourceChosen = true
                                picker.source = modelData.id
                                picker.cursor = -1
                                picker.load()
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
                            readonly property bool keyboardRow: picker.cursor >= 0 && picker.repos[picker.cursor]
                                    && picker.repos[picker.cursor].url === modelData.url
                            color: rHover.hovered || keyboardRow ? Qt.tint(Ui.raised, Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.85)) : "transparent"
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

        // 1 px vertical divider between the columns (canvas v13): the modal's full
        // height, centred in the gutter with 16 px of air each side
        Rectangle {
            x: leftCol.x + leftCol.width
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: 1
            color: Ui.line
        }
    }

    // one source row: an account, or the pinned "Add from URL" (compact: icon + label pill)
    component RepoSourceRow: Rectangle {
        id: row
        objectName: "sourceRow"
        required property var modelData
        property bool selected: false
        property bool compact: false
        signal clicked()
        // the name alone; rows from before names fall back to the kind's name
        property string connLabel: modelData.kind === "url" ? qsTr("Add from URL")
                                    : (modelData.name || "").trim() || Ui.connKindName(modelData.kind)
        property string subWho: modelData.account ? "@" + modelData.account : ""
        property string subLabel: {
            if (modelData.kind === "url") return qsTr("Any https:// or ssh:// address")
            const n = picker.countWord(modelData.id)
            return [subWho, n].filter(x => x).join(" · ")
        }
        // the same lights as Settings → Git
        readonly property color lamp: modelData.kind === "url" ? "transparent"
                                      : Ui.tokenExpiry(modelData).state === "expired" ? Ui.bad
                                      : Ui.tokenExpiry(modelData).state === "soon" || !modelData.ready ? Ui.warn : Ui.ok
        height: 43 // 5 px of vertical padding around the content (the user's "padding too big")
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
                size: 30
                icon: row.modelData.kind === "github" ? "git-pull-request" : row.modelData.kind === "gitlab" ? "git-merge" : "link"
                tint: row.selected ? Ui.accent : row.modelData.kind === "gitlab" ? "#fc6d26"
                      : row.modelData.kind === "url" ? Ui.muted : Ui.text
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
                    // one-line sub-line with an ellipsis safety; the URL helper wraps to two lines
                    wrapMode: row.modelData.kind === "url" ? Text.Wrap : Text.NoWrap
                    maximumLineCount: row.modelData.kind === "url" ? 2 : 1
                    elide: Text.ElideRight
                    visible: text !== ""
                    // when the joined line doesn't fit, the count is dropped rather than
                    // elided right after the separator
                    text: row.modelData.kind === "url" ? row.subLabel
                          : subFit.implicitWidth > parent.width ? row.subWho : row.subLabel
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
        HoverHandler { id: aHover; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: row.clicked() }
    }

    // corner close: the accent wash is the only feedback (a plain selection wash
    // reads as the modal's own background)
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