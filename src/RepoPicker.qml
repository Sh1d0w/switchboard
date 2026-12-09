import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Pick a repository from a connected GitHub/GitLab account, or enter any git URL.
// The picker stays open: a tap toggles a repository in the project (the parent decides), so the
// filter stays put and several repositories matching it can be added in one session. A row
// whose URL is already in the project shows a green check and is removed by the same tap.
Popup {
    id: picker
    signal picked(string name, string url, string conn)
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    anchors.centerIn: Overlay.overlay
    width: 560
    height: 520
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
    property bool sourceChosen: false // the user tapped a chip: the source is kept, not re-picked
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

    function pickDefault() {
        const ready = backend.connections.filter(c => c.ready)
        if (picker.sourceChosen) {
            // the user picked a chip: kept as it is; only a vanished connection falls back
            if (source !== "" && ready.every(c => c.id !== source)) {
                source = ready.length ? ready[0].id : ""
                load()
            }
            return
        }
        source = ready.length ? ready[0].id : ""
        load()
    }
    onOpened: { search.text = ""; sourceChosen = false; pickDefault(); backend.loadConnections() }
    Connections {
        target: backend
        function onConnectionsChanged() { if (picker.opened) picker.pickDefault() }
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

    contentItem: Item {
        ColumnLayout {
        spacing: 10
        anchors.fill: parent
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: 18
            Layout.rightMargin: 60
            Layout.topMargin: 16
            text: qsTr("Add a repository")
            color: Ui.strong
            font.pixelSize: Ui.fontLarge + 1
            font.weight: Font.DemiBold
        }
        Flow {
            Layout.fillWidth: true
            Layout.leftMargin: 18
            Layout.rightMargin: 18
            spacing: 6
            Repeater {
                model: backend.connections.filter(c => c.ready).concat([{ id: "", kind: "url", account: "" }])
                delegate: Chip {
                    required property var modelData
                    text: modelData.kind === "url" ? qsTr("Git URL") : Ui.connLabel(modelData)
                    filled: picker.source === modelData.id
                    tint: picker.source === modelData.id ? Ui.accent : Ui.muted
                    clickable: true
                    onClicked: { picker.sourceChosen = true; picker.source = modelData.id; picker.load() }
                }
            }
        }
        // connection: search + list
        Field {
            id: search
            objectName: "repoSearch"
            visible: picker.source !== ""
            Layout.fillWidth: true
            Layout.leftMargin: 18
            Layout.rightMargin: 18
            placeholderText: qsTr("Search repositories")
            onTextEdited: debounce.restart()
        }
        ListView {
            visible: picker.source !== ""
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: picker.repos
            ScrollBar.vertical: ScrollBar {}
            delegate: Rectangle {
                required property var modelData
                objectName: "repoRow"
                width: ListView.view.width
                height: 52
                color: rHover.hovered ? Ui.selection : "transparent"
                Behavior on color { ColorAnimation { duration: Ui.fast } }
                readonly property bool added: picker.normAddedUrls.indexOf(picker.normUrl(modelData.url)) >= 0
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    x: 18
                    width: parent.width - 36
                    spacing: 2
                    Row {
                        spacing: 6
                        Text { textFormat: Text.PlainText; anchors.verticalCenter: parent.verticalCenter; text: modelData.full_name; color: Ui.strong; font.pixelSize: Ui.fontBody }
                        Icon { anchors.verticalCenter: parent.verticalCenter; visible: modelData.private; name: "lock"; size: 14; color: Ui.muted }
                        Icon { anchors.verticalCenter: parent.verticalCenter; visible: added; objectName: "addedCheck"; name: "check"; size: 16; color: Ui.ok }
                    }
                    Text { textFormat: Text.PlainText; width: parent.width; text: modelData.description || ""; color: Ui.muted; font.pixelSize: Ui.fontSmall; elide: Text.ElideRight; visible: text !== "" }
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
        // plain URL
        ColumnLayout {
            visible: picker.source === ""
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 18
            Layout.rightMargin: 18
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
            PrimaryButton {
                objectName: "urlAdd"
                Layout.alignment: Qt.AlignRight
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
        Item { Layout.preferredHeight: 8 }
        }

        // corner close: anchored to the modal itself, over the layout's top-right corner.
        // Drawn under the layout (z: -1): a connection chip can reach the corner once the
        // list wraps, and there the chip is what the user sees and aims at — it must keep
        // the tap, or a tap meant for a chip closes the picker. Hover does not survive the
        // trade: Qt Quick gives it to the topmost item under the cursor, so where a chip
        // covers the corner the chip takes it and the close stays dark — and an unselected
        // chip is transparent, so nothing lights there at all. Everywhere else the corner
        // lights as usual, the wash filling the whole 40px hit area. No tooltip: one floats
        // above the button, half outside the modal's top edge, and fights the cursor at its
        // top edge.
        // The wash uses the accent tint — a plain Ui.selection wash is indistinguishable
        // from the modal's own background.
        Item {
            id: pickerClose
            objectName: "pickerClose"
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.topMargin: 12
            anchors.rightMargin: 12
            width: 40
            height: 40
            z: -1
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
}
