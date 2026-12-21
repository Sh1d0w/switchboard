import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Operator: the server's own assistant (switchboard-core: docs/site/reference/operator.md), in
// place of the chat while it shows (the sidebar's entry, Ctrl+O). A conversation is about
// the server or one project (its scope, picked in the header: a new conversation in that
// scope); the header's list reopens the older ones. Its transcript is the chat's rows
// (backend.operatorChat), with Operator's own: a change it proposes (Approve / Deny), its health
// check and its feed posts (Undo). Nothing in its text leads out of the app: links are plain
// text, its deep links buttons.
Item {
    id: page
    objectName: "operatorPage"
    property alias composer: box.input
    readonly property bool menuOpen: scopeMenu.visible || convMenu.visible // (Esc closes them first)
    signal openSettings() // Settings → Operator
    signal openThread(string id)
    signal openControlRoom()

    readonly property var conv: backend.operatorConversation
    readonly property bool running: !!conv.running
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
    readonly property string scopeLabel: scopeName(backend.operatorScope, conv.scope === backend.operatorScope ? conv.scope_name : "")

    // The first time it shows: a new conversation about the open project (or the server)
    property bool started: false
    onVisibleChanged: {
        if (!visible || started)
            return
        started = true
        if (backend.operatorConversationId === "")
            backend.newOperatorConversation(backend.projectId)
    }

    Connections {
        target: backend
        // Operator gone (the server's /whoami): when it is back, the page starts again as new
        function onServerChanged() { if (!backend.operatorSupported) page.started = false }
        // not sent: the text comes back (unless something new was written meanwhile)
        function onOperatorSendFailed(text, error) {
            backend.toast(qsTr("Not sent: %1").arg(error))
            if (box.input.text.trim() === "") {
                box.input.text = text
                box.input.cursorPosition = box.input.length
            }
        }
    }
    // another conversation (or a new one): its end shows
    readonly property string convId: backend.operatorConversationId
    onConvIdChanged: list.atEnd = true

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ---- header: Operator, its scope, the conversations ----
        Item {
            Layout.fillWidth: true
            implicitHeight: 56
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 22
                anchors.rightMargin: 18
                spacing: 10
                Icon { name: "headset"; size: 18; color: Ui.accent }
                Text {
                    textFormat: Text.PlainText
                    text: qsTr("Operator")
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody + 3
                    font.weight: Font.DemiBold
                }
                Segmented {
                    objectName: "operatorTabs"
                    cellMin: 112
                    visible: backend.workflowsSupported
                    small: true
                    options: [{ key: "conv", label: qsTr("Conversations") }, { key: "cr", label: qsTr("Control Room") }]
                    current: "conv"
                    onPicked: k => { if (k === "cr") page.openControlRoom() }
                }
                Chip { // the scope: picking another starts a new conversation there
                    id: scopeChip
                    objectName: "operatorScope"
                    icon: backend.operatorScope === "" ? "server" : "folder-git-2"
                    text: page.scopeLabel
                    tint: Ui.text
                    clickable: true
                    implicitHeight: 26
                    maximumWidth: 220
                    tip: qsTr("What this conversation is about: the server, or one project")
                    onClicked: scopeMenu.open()
                }
                Item { Layout.fillWidth: true }
                Chip { // the conversations, newest first
                    id: convChip
                    objectName: "operatorConversations"
                    visible: backend.operatorConversations.length > 0
                    icon: "history"
                    text: page.conv.title || qsTr("Conversations")
                    tint: Ui.text
                    clickable: true
                    implicitHeight: 26
                    maximumWidth: 260
                    tip: qsTr("Earlier conversations")
                    onClicked: convMenu.open()
                }
                PrimaryButton {
                    objectName: "operatorNew"
                    icon: "plus"
                    text: qsTr("New conversation")
                    quiet: true
                    implicitHeight: 30
                    onClicked: { backend.newOperatorConversation(backend.operatorScope); box.input.forceActiveFocus() }
                }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Ui.line; opacity: 0.6 }
        }

        // ---- off, or no model it can use: Settings says why ----
        Rectangle {
            objectName: "operatorBlocked"
            visible: page.blocker !== ""
            Layout.fillWidth: true
            Layout.margins: 14
            implicitHeight: brow.implicitHeight + 20
            radius: Math.max(Ui.radius, 10)
            color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.08)
            border.color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.4)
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
                    font.pixelSize: Ui.fontSmall + 1
                }
                PrimaryButton { objectName: "operatorBlockedOpen"; text: qsTr("Open Settings"); quiet: true; implicitHeight: 30; onClicked: page.openSettings() }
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
            }
        }

        // ---- a new conversation: what to ask ----
        Item {
            objectName: "operatorEmpty"
            visible: backend.operatorChat.count === 0 && !backend.operatorHistoryLoading
            Layout.fillWidth: true
            Layout.preferredHeight: visible ? emptyCol.implicitHeight + 24 : 0
            Column {
                id: emptyCol
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(640, parent.width - 48)
                spacing: 12
                Icon {
                    anchors.horizontalCenter: parent.horizontalCenter
                    name: "headset"
                    size: 28
                    color: Ui.accent
                }
                Text {
                    objectName: "operatorGreeting"
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: qsTr("Operator here. Which line is giving you trouble?")
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody + 3
                    font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: backend.operatorAbout !== "" ? qsTr("Ask about %1: why it is stuck, what it did, what it costs.").arg((markdown.revision, markdown.chatTitled(backend.operatorAbout)))
                        : backend.operatorScope === "" ? qsTr("Ask about the server: its health, models, machines and what agents cost.")
                        : qsTr("Ask about %1: its agents, why one is stuck, its settings.").arg(page.scopeLabel)
                    color: Ui.muted
                    font.pixelSize: Ui.fontBody
                }
                Flow {
                    width: parent.width
                    spacing: 8
                    // (centred: each line's room shared out on both sides)
                    leftPadding: Math.max(0, Math.floor((width - childrenRect.width) / 2)) // (whole pixels: a half-pixel x clips a chip's border)
                    Repeater {
                        model: [qsTr("Run a health check"), qsTr("What did agents cost this week?"),
                                qsTr("Anything waiting on me?"), qsTr("Which models are slow?")]
                        delegate: Chip {
                            required property string modelData
                            objectName: "operatorSuggestion"
                            text: modelData
                            tint: Ui.accent
                            // (not while one is on its way: a second tap sends nothing twice)
                            clickable: page.blocker === "" && !backend.operatorSending
                            implicitHeight: 28
                            onClicked: backend.operatorSend(modelData)
                        }
                    }
                }
            }
        }

        Composer {
            id: box
            Layout.fillWidth: true
            overlay: page
            extras: false // (no project's files, skills, @models or #artifacts)
            working: page.running
            canSendNow: false // (a message sent while it works waits for its turn to end)
            inputName: "operatorInput"
            scopeIcon: backend.operatorScope === "" ? "server" : "folder-git-2"
            scopeText: page.scopeLabel
            placeholder: page.running ? qsTr("Queued until Operator's turn ends") : qsTr("Ask Operator about your server, agents or settings")
            onSubmitted: (text) => { list.atEnd = true; backend.operatorSend(text) }
            onStopRequested: backend.operatorStop()
        }
    }

    // The menus under the header's chips: a list of rows, Up/Down and Enter pick.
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
        function pick(i) { if (i >= 0 && i < rows.length) { picked(rows[i].id); close() } }
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast } }
        exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Ui.fast } }
        background: Rectangle {
            color: Ui.raised
            radius: Math.max(Ui.radius, 10)
            border.color: Ui.line
            SoftShadow { z: -1; anchors.fill: parent; radius: parent.radius; offsetY: 6; blur: 22 }
        }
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
                boundsBehavior: Flickable.StopAtBounds
                delegate: Item {
                    id: row
                    required property var modelData
                    required property int index
                    objectName: "pickRow"
                    readonly property string rowId: modelData.id
                    width: ListView.view.width
                    height: 40
                    Rectangle {
                        anchors.fill: parent
                        radius: Ui.smallRadius
                        color: menu.hi === row.index || rowHover.hovered ? Ui.selection : "transparent"
                    }
                    Rectangle { // the open one
                        visible: menu.current === row.modelData.id
                        anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter
                        width: 3; height: 18; radius: 1.5
                        color: Ui.accent
                    }
                    HoverHandler { id: rowHover; cursorShape: Qt.PointingHandCursor }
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
                                font.pixelSize: Ui.fontSmall + 1
                                elide: Text.ElideRight
                            }
                            Text {
                                width: parent.width
                                visible: text !== ""
                                textFormat: Text.PlainText
                                text: row.modelData.sub || ""
                                color: Ui.muted
                                font.pixelSize: Ui.fontSmall - 1
                                elide: Text.ElideRight
                            }
                        }
                        StatusLamp { visible: !!row.modelData.running; status: "running" }
                        Rectangle { // its proposals waiting for an answer
                            visible: (row.modelData.waiting || 0) > 0
                            implicitWidth: wn.implicitWidth + 12; implicitHeight: 18; radius: 9
                            color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.18)
                            Text { id: wn; anchors.centerIn: parent; textFormat: Text.PlainText; text: row.modelData.waiting || 0; color: Ui.bad; font.pixelSize: Ui.fontSmall - 1; font.bold: true }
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
        anchor: convChip
        alignRight: true
        heading: qsTr("Conversations")
        current: backend.operatorConversationId
        deletable: true
        rows: backend.operatorConversations.map(c => ({ id: c.id, title: c.title || qsTr("New conversation"),
                                                       sub: page.scopeName(c.scope || "", c.scope_name),
                                                       icon: (c.scope || "") === "" ? "server" : "folder-git-2",
                                                       waiting: c.waiting || 0, running: !!c.running }))
        onPicked: (id) => backend.openOperatorConversation(id)
        onDeleted: (id) => backend.deleteOperatorConversation(id)
    }
}
