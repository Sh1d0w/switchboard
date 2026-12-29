import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Operator: the server's own assistant (switchboard-core: docs/site/reference/operator.md), in
// place of the chat while it shows. A conversation is over every project (operatorGlobal; an
// older server's has a scope, picked in the header). Nothing in its text leads out of the app:
// links are plain text, its deep links buttons.
Item {
    id: page
    objectName: "operatorPage"
    property alias composer: box.input
    readonly property bool menuOpen: scopeMenu.visible || moreMenu.menuOpen || convMenu.visible || following.open || modelPicker.visible // (Esc closes them first)
    signal openSettings() // Settings → Operator
    signal openThread(string id)
    signal openImage(var items, int index)
    signal openDocument(var doc)
    signal saveImage(var item)

    readonly property var conv: backend.operatorConversation
    readonly property bool running: !!conv.running
    readonly property bool readOnly: !!conv.read_only
    readonly property bool global: backend.operatorGlobal
    readonly property var settings: backend.operatorSettings
    readonly property bool loaded: settings.enabled !== undefined
    // what keeps it from answering ("" nothing): off, no model, or a model that can't
    readonly property string blocker: !loaded ? ""
                                    : !settings.enabled || !settings.model_id ? qsTr("Operator is off. Turn it on and pick its model in Settings → Operator.")
                                    : !settings.model_ok ? qsTr("Operator's model can't be used: it must be on and pass the tool-call test. Pick another in Settings → Operator.")
                                    : ""
    // a scope's name: Server, or the project's (the conversation's own word for one this app
    // doesn't list)
    function scopeName(scope, named) {
        if (scope === "")
            return qsTr("Server")
        const p = backend.projects.find(x => x.id === scope)
        return p ? (p.name || p.id) : (named || scope)
    }
    // a conversation's second line in the list
    function convSub(c) {
        if (!page.global || (c.scope || "") !== "")
            return scopeName(c.scope || "", c.scope_name) + (c.read_only ? " · " + qsTr("only to read") : "")
        const n = (c.following || []).length
        return n === 1 ? qsTr("Following 1 chat") : n > 0 ? qsTr("Following %1 chats").arg(n) : c.origin_name ? qsTr("From %1").arg(c.origin_name) : ""
    }
    readonly property string scopeLabel: scopeName(backend.operatorScope, conv.scope === backend.operatorScope ? conv.scope_name : "")

    function startNew() { backend.newOperatorConversation(backend.operatorScope); box.input.forceActiveFocus() }

    // the newest other conversation with changes to answer
    readonly property var waitsElsewhere: backend.operatorConversations.find(c => c.waiting > 0 && c.id !== backend.operatorConversationId) || null

    // The first time it shows: what waits for an answer, else a new conversation (an older
    // server: about the open project)
    property bool started: false
    onVisibleChanged: {
        if (!visible || started)
            return
        started = true
        if (backend.operatorConversationId !== "")
            return
        if (waitsElsewhere && !waitsElsewhere.read_only)
            backend.openOperatorConversation(waitsElsewhere.id)
        else
            backend.newOperatorConversation(backend.projectId)
    }

    Connections {
        target: backend
        // Operator gone (the server's /whoami): when it is back, the page starts again as new
        function onServerChanged() { if (!backend.operatorSupported) page.started = false }
        function onOperatorDraft(text) { // (after what is being written)
            const was = box.input.text.replace(/\s+$/, "")
            if (!was.endsWith(text.trim())) box.input.text = was === "" ? text : was + "\n\n" + text
            box.input.cursorPosition = box.input.length
            box.input.forceActiveFocus()
        }
        // not sent: the text comes back (unless something new was written meanwhile)
        function onOperatorSendFailed(text, error, attachments, conversation) {
            backend.toast(qsTr("Not sent: %1").arg(error))
            if (box.input.text.trim() === "") {
                box.input.text = text
                box.input.cursorPosition = box.input.length
            }
            if (attachments.length > 0 && box.strip.countFor(conversation) === 0) box.strip.restoreTo(attachments, conversation)
        }
        function onOperatorConversationMade(id) { box.strip.adopt(id) }
        function onOperatorConversationNotMade(error) { box.strip.adoptFailed(error) }
        function onOperatorFilesDropped(id) {
            if (id === box.chatId) box.sendQueued = false
            box.strip.drop(id)
        }
    }
    Connections {
        target: box.strip
        function onNeedsChat() { backend.startOperatorDraft() }
        function onEmptied() { backend.discardOperatorDraft() }
    }
    // another conversation (or a new one): its end shows
    readonly property string convId: backend.operatorConversationId
    onConvIdChanged: {
        list.atEnd = true
        if (box.chatId !== "") box.sendQueued = false // (a waiting send stays with its conversation; a new one's goes on once it's made)
        box.chatId = convId
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ---- the page's title, its scope on an older server, Stop and the menu ----
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 18
            Layout.preferredHeight: 64
            Layout.fillHeight: false
            spacing: 8
            Text {
                textFormat: Text.PlainText
                text: qsTr("Operator")
                color: Ui.strong
                font.pixelSize: Ui.fontHead
                font.weight: Font.DemiBold
            }
            Chip { // the scope: picking another starts a new conversation there
                id: scopeChip
                objectName: "operatorScope"
                visible: !page.global
                icon: backend.operatorScope === "" ? "server" : "folder-git-2"
                text: page.scopeLabel
                tint: Ui.text
                clickable: true
                implicitHeight: 26
                maximumWidth: 220
                tip: qsTr("What this conversation is about: the server, or one project")
                onClicked: scopeMenu.open()
            }
            Text { // (which one is open: an earlier one's title)
                objectName: "operatorConversationTitle"
                Layout.fillWidth: true
                Layout.leftMargin: 8
                Layout.rightMargin: 8
                textFormat: Text.PlainText
                text: page.conv.title || ""
                color: Ui.muted
                font.pixelSize: Ui.fontBody
                elide: Text.ElideRight
            }
            IconButton {
                objectName: "operatorStop"
                visible: page.running
                icon: "square"
                iconSize: 14
                tint: Ui.bad
                hoverTint: Ui.bad
                tip: qsTr("Stop Operator")
                onClicked: backend.operatorStop()
            }
            RowMenu {
                id: moreMenu
                objectName: "operatorMenu"
                items: [{ key: "new", icon: "plus", label: qsTr("New conversation") }]
                       .concat(backend.operatorConversations.length > 0 ? [{ key: "earlier", icon: "history", label: qsTr("Earlier conversations") }] : [])
                       .concat([{ key: "settings", icon: "settings", label: qsTr("Operator settings") }])
                onPicked: (k) => k === "new" ? page.startNew() : k === "earlier" ? convMenu.open() : page.openSettings()
            }
        }

        // ---- off, or no model it can use: Settings says why ----
        Rectangle {
            objectName: "operatorBlocked"
            visible: page.blocker !== ""
            Layout.fillWidth: true
            Layout.margins: 14
            implicitHeight: brow.implicitHeight + 20
            radius: Ui.cardCorner
            color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.08)
            RowLayout {
                id: brow
                x: 14; y: 10
                width: parent.width - 28
                spacing: 10
                Icon { name: "triangle-alert"; size: 15; color: Ui.warn }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: page.blocker
                    color: Ui.text
                    font.pixelSize: Ui.fontBody
                }
                PrimaryButton { objectName: "operatorBlockedOpen"; text: qsTr("Open Settings"); quiet: true; implicitHeight: 30; onClicked: page.openSettings() }
            }
        }

        // ---- changes that wait in another conversation ----
        Rectangle {
            objectName: "operatorElsewhere"
            visible: page.waitsElsewhere !== null
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            Layout.bottomMargin: 8
            implicitHeight: 44
            radius: Ui.cardCorner
            color: Ui.fill
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 7
                spacing: 10
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    text: {
                        const c = page.waitsElsewhere
                        if (!c) return ""
                        const title = c.title || qsTr("New conversation")
                        return c.waiting === 1 ? qsTr("1 change waits for your answer in “%1”").arg(title) : qsTr("%1 changes wait for your answer in “%2”").arg(c.waiting).arg(title)
                    }
                    color: Ui.text
                    font.pixelSize: Ui.fontBody
                }
                PrimaryButton { objectName: "operatorElsewhereOpen"; text: qsTr("Open"); quiet: true; implicitHeight: 30; onClicked: backend.openOperatorConversation(page.waitsElsewhere.id) }
            }
        }

        // ---- the transcript ----
        ListView {
            id: list
            objectName: "operatorTranscript"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: backend.operatorChat
            spacing: 6
            topMargin: 12
            bottomMargin: 12
            boundsBehavior: Flickable.StopAtBounds
            cacheBuffer: 1600
            ScrollBar.vertical: ScrollBar {
                policy: ScrollBar.AsNeeded
                // (dragged: no movement of the list's, so the pin is told here)
                onPressedChanged: list.atEnd = !pressed && list.atBottom()
            }
            // Stays at the end while the user is there; scrolling up leaves it alone.
            property bool atEnd: true
            function atBottom() { return contentY + height >= contentHeight + originY - 40 }
            onMovementEnded: atEnd = atBottom()
            TranscriptWheel {
                view: list
                onStepping: (up) => { if (up) list.atEnd = false }
                onStepped: if (list.atBottom()) list.atEnd = true
            }
            onCountChanged: if (atEnd) Qt.callLater(positionViewAtEnd)
            onContentHeightChanged: if (atEnd && !moving) Qt.callLater(positionViewAtEnd)
            delegate: MessageDelegate {
                noLinks: true
                working: page.running
                onOpenThread: (id) => page.openThread(id)
                onAsk: (text) => backend.operatorSend(text)
                onOpenImage: (items, index) => page.openImage(items, index)
                onOpenDocument: (doc) => page.openDocument(doc)
                onSaveImage: (item) => page.saveImage(item)
            }
        }

        // ---- a new conversation: what to ask ----
        Item {
            objectName: "operatorEmpty"
            visible: backend.operatorChat.count === 0 && !backend.operatorHistoryLoading && !page.readOnly
            Layout.fillWidth: true
            Layout.preferredHeight: visible ? emptyCol.implicitHeight + 24 : 0
            Column {
                id: emptyCol
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(640, parent.width - 48)
                spacing: 12
                Text {
                    objectName: "operatorGreeting"
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: qsTr("Operator here. Which line is giving you trouble?")
                    color: Ui.strong
                    font.pixelSize: Ui.fontTitle
                    font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: backend.operatorAbout !== "" ? qsTr("Ask about %1: why it is stuck, what it did, what it costs.").arg((markdown.revision, markdown.chatTitled(backend.operatorAbout)))
                        : page.global ? qsTr("Ask about any project, its agents or the server. It can message agents and start work once you approve.")
                        : backend.operatorScope === "" ? qsTr("Ask about the server: its health, models, machines and what agents cost.")
                        : qsTr("Ask about %1: its agents, why one is stuck, its settings.").arg(page.scopeLabel)
                    color: Ui.muted
                    font.pixelSize: Ui.fontBody
                }
                Grid {
                    anchors.horizontalCenter: parent.horizontalCenter
                    columns: parent.width >= 480 ? 2 : 1
                    spacing: 8
                    horizontalItemAlignment: Grid.AlignHCenter
                    Repeater {
                        model: [qsTr("Run a health check"), qsTr("What did agents cost this week?"),
                                qsTr("Anything waiting on me?"), qsTr("Which models are slow?")]
                        delegate: Chip {
                            required property string modelData
                            objectName: "operatorSuggestion"
                            text: modelData
                            tint: Ui.text
                            // (not while one is on its way: a second tap sends nothing twice)
                            clickable: page.blocker === "" && !backend.operatorSending
                            implicitHeight: 28
                            onClicked: backend.operatorSend(modelData)
                        }
                    }
                }
            }
        }

        OperatorFollowing {
            id: following
            Layout.fillWidth: true
            conv: page.conv
            onOpenThread: (id) => page.openThread(id)
        }

        // ---- from when a conversation had one project: only read ----
        Rectangle {
            objectName: "operatorReadOnly"
            visible: page.readOnly
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: Math.min(800, page.width - 40)
            Layout.bottomMargin: 18
            implicitHeight: oldRow.implicitHeight + 20
            radius: Ui.cardCorner
            color: Ui.surface
            border.color: Ui.line
            RowLayout {
                id: oldRow
                x: 14; y: 10
                width: parent.width - 28
                spacing: 10
                Icon { name: "history"; size: 15; color: Ui.muted }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: qsTr("This conversation is from when Operator knew one project at a time, %1. You can read it and answer its cards; start a new one to go on.").arg(page.scopeLabel)
                    color: Ui.text
                    font.pixelSize: Ui.fontBody
                }
                PrimaryButton { objectName: "operatorReadOnlyNew"; text: qsTr("New conversation"); icon: "plus"; quiet: true; implicitHeight: 30; onClicked: page.startNew() }
            }
        }

        // ---- where the files of this message go, and what Operator can't open ----
        Column {
            id: fileNotes
            objectName: "operatorFileNotes"
            readonly property bool remote: page.loaded && page.settings.model_local === false
            visible: box.visible && box.strip.count > 0 && (remote || box.strip.remarks.length > 0)
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: Math.min(800, page.width - 40) - 32
            Layout.topMargin: 4
            spacing: 4
            Repeater {
                model: (fileNotes.remote ? [{ icon: "cloud-upload", text: qsTr("What Operator reads of these files goes to %1. Images go as they are.").arg(Ui.providerOf(page.settings.model_id || "") || qsTr("its model's provider")) }] : [])
                       .concat(box.strip.remarks.map(r => ({ icon: "info", text: qsTr("%1: %2").arg(r.name).arg(r.note) })))
                delegate: Row {
                    required property var modelData
                    spacing: 7
                    Icon { name: modelData.icon; size: 13; color: Ui.muted; y: 2 }
                    Text {
                        width: Math.min(implicitWidth, fileNotes.width - 20)
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        text: modelData.text
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                    }
                }
            }
        }

        Composer {
            id: box
            objectName: "operatorComposer"
            visible: !page.readOnly
            Layout.fillWidth: true
            overlay: page
            extras: false // (no project's skills, @models or #artifacts)
            files: backend.operatorFiles
            strip.holders: "/operator/conversations/"
            strip.opensNew: true
            onOpenImage: (items, index) => page.openImage(items, index)
            working: page.running
            canSendNow: false // (a message sent while it works waits for its turn to end)
            inputName: "operatorInput"
            scopeIcon: backend.operatorScope === "" ? "server" : "folder-git-2"
            scopeText: page.global ? "" : page.scopeLabel
            modelChip: page.global && page.loaded
            modelSource: ({ model_id: page.settings.model_id || "", effort: page.settings.effort || "" })
            modelProject: ({})
            noModel: qsTr("No model")
            modelPickerOpen: modelPicker.visible
            onPickModel: modelPicker.open()
            placeholder: page.running ? qsTr("Queued until Operator's turn ends")
                       : page.global ? qsTr("Ask Operator about your projects, agents or server") : qsTr("Ask Operator about your server, agents or settings")
            onSubmitted: (text, push, pr, attachments) => { list.atEnd = true; backend.operatorSend(text, attachments) }
            onStopRequested: backend.operatorStop()
        }
    }

    DropOverlay {
        anchors.fill: parent
        z: 50
        visible: backend.operatorFiles && !page.readOnly
        onDropped: (urls) => box.addFiles(urls)
    }

    // The menus under the title's chip and its ••• button: a list of rows, Up/Down and Enter pick.
    component PickMenu: Popup {
        id: menu
        property Item anchor: null
        property var rows: [] // [{id, title, sub, icon, waiting, running}]
        property string current: ""
        property bool deletable: false
        property bool alignRight: false
        property string heading: ""
        signal picked(string id)
        signal deleted(string id)
        property int hi: 0
        parent: anchor
        x: alignRight && anchor ? anchor.width - width : 0
        y: anchor ? anchor.height + 6 : 0
        width: 320
        modal: false
        focus: true
        padding: 6
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        onAboutToShow: hi = Math.max(0, rows.findIndex(r => r.id === current))
        // the pointer picks a row when it moves, not when rows move under it
        property var seen: null
        function hover(at, p) {
            if (seen && seen.x === p.x && seen.y === p.y) return
            seen = Qt.point(p.x, p.y)
            hi = at
        }
        function pick(i) { if (i >= 0 && i < rows.length) { picked(rows[i].id); close() } }
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast } }
        exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Ui.fast } }
        background: Glass {}
        contentItem: Column {
            spacing: 2
            focus: true
            Keys.onUpPressed: menu.hi = Math.max(0, menu.hi - 1)
            Keys.onDownPressed: menu.hi = Math.min(menu.rows.length - 1, menu.hi + 1)
            Keys.onReturnPressed: menu.pick(menu.hi)
            Keys.onEnterPressed: menu.pick(menu.hi)
            Text {
                leftPadding: 8; topPadding: 4; bottomPadding: 4
                textFormat: Text.PlainText
                text: menu.heading
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
            }
            ListView {
                width: menu.availableWidth
                height: Math.min(contentHeight, 360)
                clip: true
                model: menu.rows
                currentIndex: menu.hi // (kept in view)
                boundsBehavior: Flickable.StopAtBounds
                delegate: Item {
                    id: row
                    required property var modelData
                    required property int index
                    objectName: "pickRow"
                    readonly property string rowId: modelData.id
                    width: ListView.view.width
                    height: 40
                    PickedRow {
                        anchors.fill: parent
                        lit: menu.hi === row.index
                    }
                    Rectangle { // the open one
                        visible: menu.current === row.modelData.id
                        anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter
                        width: 3; height: 18; radius: width / 2
                        color: Ui.accentInk
                    }
                    HoverHandler { cursorShape: Qt.PointingHandCursor; onPointChanged: if (hovered) menu.hover(row.index, point.scenePosition) }
                    TapHandler { onTapped: menu.pick(row.index) }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10; anchors.rightMargin: 6
                        spacing: 8
                        Icon { name: row.modelData.icon || "message-square"; size: 14; color: Ui.text }
                        Column {
                            Layout.fillWidth: true
                            Text {
                                width: parent.width
                                textFormat: Text.PlainText
                                text: row.modelData.title
                                color: Ui.strong
                                font.pixelSize: Ui.fontBody
                                elide: Text.ElideRight
                            }
                            Text {
                                width: parent.width
                                visible: text !== ""
                                textFormat: Text.PlainText
                                text: row.modelData.sub || ""
                                color: Ui.mutedOn(menu.hi === row.index)
                                font.pixelSize: Ui.fontSmall
                                elide: Text.ElideRight
                            }
                        }
                        StatusLamp { visible: !!row.modelData.running; status: "running" }
                        Rectangle { // its proposals waiting for an answer
                            visible: (row.modelData.waiting || 0) > 0
                            implicitWidth: wn.implicitWidth + 12; implicitHeight: 18; radius: height / 2
                            color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.18)
                            Text { id: wn; anchors.centerIn: parent; textFormat: Text.PlainText; text: row.modelData.waiting || 0; color: Ui.bad; font.pixelSize: Ui.fontSmall; font.bold: true }
                        }
                        ConfirmButton {
                            visible: menu.deletable
                            objectName: "deleteConversation"
                            text: qsTr("Delete")
                            confirmText: qsTr("Delete?")
                            implicitHeight: 26
                            onConfirmed: menu.deleted(row.modelData.id)
                        }
                    }
                }
            }
        }
    }

    ModelPicker { // Operator's model and effort, as Settings → Operator sets them
        id: modelPicker
        objectName: "operatorModelPicker"
        chip: box.modelChipItem
        source: box.modelSource
        defaultEffort: ""
        models: Ui.operatorModels
        note: qsTr("Its provider sees text from every project. Only models that passed the tool-call test are listed.")
        effortTip: qsTr("Default: the model's own.")
        apply: (id, effort) => backend.setOperatorSettings({ model_id: id, effort: effort })
    }

    PickMenu {
        id: scopeMenu
        objectName: "operatorScopeMenu"
        anchor: scopeChip
        heading: qsTr("A new conversation about")
        current: backend.operatorScope
        rows: [{ id: "", title: qsTr("Server"), sub: qsTr("Settings, machines, models, health"), icon: "server" }].concat(
                  backend.projects.map(p => ({ id: p.id, title: p.name || p.id, sub: qsTr("Its agents, chats and settings"), icon: "folder-git-2" })))
        onPicked: (id) => { backend.newOperatorConversation(id); box.input.forceActiveFocus() }
    }

    PickMenu {
        id: convMenu
        objectName: "operatorConversationMenu"
        anchor: moreMenu
        alignRight: true
        heading: qsTr("Conversations")
        current: backend.operatorConversationId
        deletable: true
        rows: backend.operatorConversations.map(c => ({ id: c.id, title: c.title || qsTr("New conversation"),
                                                       sub: page.convSub(c),
                                                       icon: (c.scope || "") !== "" ? "folder-git-2" : page.global ? "message-square" : "server",
                                                       waiting: c.waiting || 0, running: !!c.running }))
        onPicked: (id) => backend.openOperatorConversation(id)
        onDeleted: (id) => backend.deleteOperatorConversation(id)
    }
}
