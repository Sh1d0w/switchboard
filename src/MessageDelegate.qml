import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Switchboard

// One transcript row. Each kind has its own look; all share the column width so
// the conversation reads as one calm column.
Item {
    id: msg
    required property int index
    required property string kind
    required property string text
    required property string title
    required property string status
    required property string detail
    required property bool streaming
    required property var meta
    required property bool fresh
    required property double ts // when it arrived (ms): identifies it for the session
    property real columnWidth: 720
    signal openThread(string id)
    signal openImage(var items, int index) // a message's pictures, and the one to show
    signal openDocument(var doc)           // a document's page viewer (DocumentCard.documentInfo())
    signal saveImage(var item) // a picture's Download
    signal markDone(string id, string title)
    signal endConsult(string id) // a consult agent's card: End
    property bool working: false // the chat's agent is running (the newest work row is live)
    // Operator's transcript: its text leads nowhere out of the app (RichMessage.noLinks), and
    // its rows are not the open chat's (its running command, Send now and Interrupt are that
    // chat's agent's: never shown or pressed from here)
    property bool noLinks: false
    signal ask(string text) // (Operator's health check: "look into it" sends this)
    readonly property bool isLast: ListView.view ? index === ListView.view.count - 1 : false

    width: ListView.view ? ListView.view.width : columnWidth
    height: loader.item ? loader.item.implicitHeight + (kind === "tool" || kind === "work" ? 2 : 10) : 0

    readonly property real colW: Math.min(columnWidth, width - 48)
    readonly property real colX: (width - colW) / 2

    // Messages that arrive live rise in gently; history appears at rest. The animation is
    // made only for those (from the view's shared `entrance`): a row of history scrolled into
    // view makes nothing for it.
    property Component entrance: null
    opacity: fresh && entrance ? 0 : 1
    Component.onCompleted: if (fresh && entrance) entrance.createObject(msg, {row: msg, lift: loader}).start()

    Loader {
        id: loader
        x: msg.colX
        y: msg.fresh && msg.entrance ? 10 : 0
        width: msg.colW
        // (a switch, not an object literal: nothing allocated per row, and only an approval's
        // choice depends on its meta)
        sourceComponent: {
            switch (msg.kind) {
            case "user": return userC
            case "assistant": return assistantC
            case "reasoning": return reasoningC
            case "tool": return toolC
            case "work": return workC
            case "helper": return helperC
            case "consult": return consultC
            case "agent": return agentC
            case "compaction": return compactionC
            case "media": return mediaC
            case "mediaGroup": return mediaGroupC
            case "helperMedia": return helperMediaC
            case "artifact": return msg.meta.kind === "video" && msg.status !== "deleted" ? videoArtifactC : artifactC
            case "question": return questionC
            case "error": return errorC
            case "memoryTidy": return tidyC
            case "git": return gitC
            case "automation": return automationC
            case "reviewreply": return reviewReplyC
            case "advice": return adviceC
            case "op_proposal": return opProposalC
            case "op_health": return opHealthC
            case "op_feed_post": return opPostC
            case "approval": {
                const action = msg.meta.action
                return action === "skill_save" || action === "skill_import" || action === "skill_delete" ? skillApprovalC : action === "automation_save" ? automationApprovalC
                     : action === "bootstrap_save" ? bootstrapApprovalC
                     : action === "mcp_call" ? mcpApprovalC : approvalC
            }
            }
            return systemC
        }
    }

    // What the agent said right after its own question or report, as its turn ended (a short
    // line, ChatModel::settleTurn): dim, under the card, selectable; Copy gives it as written.
    component SaidAfterLine: Item {
        id: sa
        property string said: ""
        visible: said !== ""
        height: visible ? afterText.implicitHeight + 4 : 0
        HoverHandler { id: afterHover }
        TextEdit {
            id: afterText
            objectName: "saidAfter"
            Accessible.role: Accessible.StaticText
            Accessible.name: sa.said
            x: 16; y: 2
            width: parent.width - 16 - 30
            textFormat: TextEdit.PlainText // (without markup's marks, as a caption)
            text: sa.said.replace(/`/g, "").replace(/\*\*|__/g, "")
            color: Ui.muted
            font.pixelSize: Ui.fontSmall + 1
            font.italic: true
            wrapMode: TextEdit.Wrap
            readOnly: true
            selectByMouse: true
            selectionColor: Ui.selection
        }
        CopyButton {
            x: parent.width - width
            y: -2
            text: sa.said
            tip: qsTr("Copy message")
            opacity: afterHover.hovered || hovered || copied ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Ui.fast } }
        }
    }

    // ---- the agent consulted the advisor: its question, and the advice (folded to a few lines) ----
    Component {
        id: adviceC
        Rectangle {
            id: adv
            // opened: kept by the model (meta.open, ChatModel::setAdviceOpen), so a rebuilt
            // transcript keeps it; a view without one keeps it here
            property bool openHere: false
            readonly property bool open: msg.meta.open !== undefined ? !!msg.meta.open : openHere
            function toggle() {
                const model = msg.ListView.view ? msg.ListView.view.model : null
                if (model && model.setAdviceOpen)
                    model.setAdviceOpen(msg.index, !open)
                else
                    openHere = !openHere
            }
            readonly property string situation: msg.meta.situation || ""
            implicitHeight: advCol.implicitHeight + 24
            radius: Math.max(Ui.radius, 10)
            color: Ui.surface
            border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.28)
            Column {
                id: advCol
                x: 14; y: 12
                width: parent.width - 28
                spacing: 8
                Row {
                    spacing: 8
                    width: parent.width
                    Rectangle {
                        width: 24; height: 24; radius: 12
                        color: Ui.accentSoft
                        Icon { anchors.centerIn: parent; name: "sparkles"; size: 14; color: Ui.accent }
                    }
                    Text {
                        textFormat: Text.PlainText
                        anchors.verticalCenter: parent.verticalCenter
                        text: adv.situation === "plan" ? qsTr("Consulted the advisor on its plan")
                            : adv.situation === "stuck" ? qsTr("Consulted the advisor: stuck")
                            : qsTr("Consulted the advisor, as asked")
                        color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                    }
                    Text {
                        textFormat: Text.PlainText
                        anchors.verticalCenter: parent.verticalCenter
                        text: backend.modelLabel(msg.meta.model || "") + (msg.meta.ms ? " · " + (msg.meta.ms / 1000).toFixed(1) + " s" : "")
                        color: Ui.muted; font.pixelSize: Ui.fontSmall
                    }
                }
                Text {
                    textFormat: Text.PlainText
                    width: parent.width
                    text: msg.title
                    color: Ui.text; font.pixelSize: Ui.fontSmall + 1; font.italic: true
                    wrapMode: Text.Wrap
                    maximumLineCount: adv.open ? 0 : 2
                    elide: Text.ElideRight
                }
                Item { // the advice: a few lines folded, all of it opened
                    width: parent.width
                    height: adv.open ? adviceText.implicitHeight : Math.min(adviceText.implicitHeight, 96)
                    clip: true
                    Behavior on height { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                    TextEdit {
                        id: adviceText
                        width: parent.width
                        readOnly: true
                        selectByMouse: true
                        textFormat: TextEdit.RichText
                        wrapMode: TextEdit.Wrap
                        text: (theme.accent, markdown.revision, markdown.renderCached(msg.text, Ui.fontBody, msg.noLinks))
                        color: Ui.text
                        selectionColor: Ui.selection
                        onLinkActivated: (url) => msg.noLinks ? backend.openInAppLink(url) : backend.openLink(url)
                        LinkCursor {}
                    }
                }
                Text {
                    textFormat: Text.PlainText
                    visible: adviceText.implicitHeight > 96
                    objectName: "adviceToggle"
                    text: adv.open ? qsTr("Show less") : qsTr("Show all advice")
                    color: Ui.accent; font.pixelSize: Ui.fontSmall
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: adv.toggle() }
                }
            }
        }
    }

    // ---- user ----
    Component {
        id: userC
        Item {
            id: userRow
            readonly property string skill: msg.meta.skill || "" // sent as /name: the skill ran with it
            readonly property var mentions: (msg.meta && msg.meta.mentions) || [] // its @model tokens: [{model_id, text, …}]
            readonly property bool hasLinks: msg.text.toLowerCase().indexOf("](artifact:") >= 0 // artifact links ("#" in the composer): coloured, a click opens one
            readonly property bool hasHash: msg.text.indexOf("#") >= 0 // (maybe hex colours: they get swatches)
            // files sent with it: [{sha, name, mime, size}]
            readonly property var attachments: (msg.meta && msg.meta.attachments) || []
            // sent while the agent works: it waits for the agent's current step to end (CHAT-014)
            readonly property bool queued: !!(msg.meta && msg.meta.queued)
            // Operator proposed it and the user approved its card (switchboard-core:
            // docs/site/reference/operator.md, "send_message"): the user's message, with a note
            readonly property bool viaOperator: !!(msg.meta && msg.meta.via === "operator")
            implicitHeight: userCol.height + 6
            Column {
                id: userCol
                anchors.right: parent.right
                spacing: 6
                Loader { // (made only for a message that has files: most have none)
                    opacity: userRow.queued ? 0.6 : 1
                    Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                    anchors.right: parent.right
                    active: userRow.attachments.length > 0
                    sourceComponent: Component {
                        AttachmentGrid {
                            items: userRow.attachments
                            maxWidth: msg.colW * 0.82
                            messageText: msg.text
                            onOpenImage: (items, index) => msg.openImage(items, index)
                            onOpenDocument: (doc) => msg.openDocument(doc)
                            onSaveImage: (item) => msg.saveImage(item)
                        }
                    }
                }
                Chip { // (Operator) the chat it was asked about: opens it
                    objectName: "aboutChat"
                    anchors.right: parent.right
                    visible: !!(msg.meta && msg.meta.chat)
                    icon: "message-square"
                    text: visible ? qsTr("About %1").arg((markdown.revision, markdown.chatTitled(msg.meta.chat))) : ""
                    tint: Ui.accent
                    clickable: true
                    implicitHeight: 24
                    maximumWidth: msg.colW * 0.82
                    onClicked: backend.openInAppLink("chat:" + msg.meta.chat)
                }
                Loader { // a code review (it shows its own message), or the comment a reply is on
                    anchors.right: parent.right
                    active: !!(msg.meta && (msg.meta.review || msg.meta.reply_to))
                    sourceComponent: Component {
                        ReviewCard {
                            review: (msg.meta && msg.meta.review) || null
                            replyTo: (msg.meta && msg.meta.reply_to) || null
                            text: msg.text
                            maxWidth: msg.colW * 0.82
                        }
                    }
                }
                Rectangle {
                    id: bubble
                    anchors.right: parent.right
                    visible: msg.text !== "" && !(msg.meta && msg.meta.review)
                    width: Math.min(Math.max(userText.implicitWidth, skillChip.width) + 32, msg.colW * 0.82)
                    height: userText.implicitHeight + 20 + (skillChip.visible ? skillChip.height + 6 : 0)
                    radius: Math.max(Ui.radius, 16)
                    color: Ui.accentSoft
                    border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.25)
                    opacity: userRow.queued ? 0.6 : 1 // (waiting: not part of the conversation yet)
                    Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                    SkillChip { id: skillChip; x: 14; y: 9; name: userRow.skill; visible: name !== "" }
                    TextEdit {
                        id: userText
                        objectName: "userText"
                        x: 16; y: skillChip.visible ? skillChip.height + 15 : 10
                        width: parent.width - 32
                        textFormat: TextEdit.PlainText // (what the user typed, never markup)
                        text: msg.text
                        color: Ui.strong
                        font.pixelSize: Ui.fontBody
                        wrapMode: Text.Wrap
                        readOnly: true
                        selectByMouse: true
                        selectionColor: Ui.selection
                        // An artifact link in it ("#" in the composer) shows as a chip: its kind's icon
                        // and its title, which opens the artifact; the rest of the link is in the text
                        // but takes no room (Mentions.linkChips), so a selection copies it as typed.
                        readonly property real chipIcon: Math.round(font.pixelSize * 1.05)
                        // where the links are, in the text
                        readonly property var links: userRow.hasLinks ? userMentions.linksOf(msg.text) : []
                        // moved: the chips were laid out again (the colouring, a new width)
                        property int moved: 0
                        // the open project's artifacts reloaded: a chip's kind and tooltip follow
                        property int listRev: 0
                        Connections { target: userMentions; function onChipsMoved() { userText.moved++ } }
                        Connections { target: backend; enabled: userRow.hasLinks; function onArtifactsChanged() { userText.listRev++ } }
                        // the artifact link under a point ("" none). positionAt answers the nearest
                        // place in the text, also for a point in the blank beside a line's end or
                        // under the last line: only a point on the text itself counts
                        function linkUnder(x, y) {
                            const pos = positionAt(x, y)
                            const r = positionToRectangle(pos)
                            if (y < r.y || y > r.y + r.height || Math.abs(x - r.x) > font.pixelSize) return ""
                            return userMentions.linkAt(x < r.x && pos > 0 ? pos - 1 : pos) // (the character under the point, not the gap nearest it)
                        }
                        // what a chip's tooltip says: the artifact as the project lists it now
                        function linkTipFor(id) {
                            if (id === "") return ""
                            const a = (listRev, backend.artifactBrief(id))
                            if (!a.id) return qsTr("Artifact %1 (not in this project's list)").arg(id)
                            const kind = a.kind ? String(a.kind) : qsTr("artifact")
                            return (a.title !== "" ? a.title : id) + "  ·  " + kind + (a.version > 1 ? "  ·  v" + a.version : "") + "\n" + qsTr("Click to open")
                        }
                        readonly property string chipUnder: linkHover.hovered ? linkUnder(linkHover.point.position.x, linkHover.point.position.y) : ""
                        readonly property string linkTip: linkTipFor(chipUnder)
                        Repeater { // the chips' icons, in the room the links leave for them
                            model: userText.links
                            Icon {
                                required property var modelData
                                objectName: "artifactChipIcon"
                                // (the links can come before the text is in: no place until it is)
                                readonly property rect at: (userText.moved, userText.width, userText.contentHeight, modelData.start <= userText.length ? userText.positionToRectangle(modelData.start) : Qt.rect(0, 0, 0, 0))
                                x: at.x + 2
                                y: at.y + (at.height - height) / 2
                                size: userText.chipIcon
                                name: Ui.artifactIcon((userText.listRev, backend.artifactBrief(modelData.id)).kind || "")
                                color: Ui.accent
                            }
                        }
                        HoverHandler {
                            id: linkHover
                            enabled: userRow.hasLinks
                            cursorShape: userText.chipUnder !== "" ? Qt.PointingHandCursor : Qt.IBeamCursor
                        }
                        TapHandler {
                            enabled: userRow.hasLinks
                            onTapped: (ev) => {
                                const id = userText.linkUnder(ev.position.x, ev.position.y)
                                if (id !== "") backend.openArtifact(id, 0, true, true)
                            }
                        }
                        // A hex colour's swatch (as the agents' markdown has it), in the room after
                        // its last digit (Mentions.swatches): its hex and rgb() on hover, a click
                        // copies the hex.
                        readonly property int swatchSize: Math.round(font.pixelSize * 0.8)
                        property int swatchesMoved: 0
                        Connections { target: userMentions; function onSwatchesMoved() { userText.swatchesMoved++ } }
                        Repeater {
                            model: userMentions.swatchList
                            Image {
                                id: usw
                                required property var modelData
                                objectName: "messageSwatch"
                                readonly property rect last: (userText.swatchesMoved, userText.width, userText.contentHeight, userText.positionToRectangle(modelData.end - 1))
                                readonly property rect after: (userText.swatchesMoved, userText.width, userText.contentHeight, userText.positionToRectangle(modelData.end))
                                readonly property real roomEnd: after.y === last.y ? after.x : last.x + userText.font.pixelSize * 0.6 + userMentions.swatchRoom
                                x: roomEnd - userMentions.swatchRoom + 2
                                y: last.y + (last.height - height) / 2
                                width: userText.swatchSize
                                height: userText.swatchSize
                                source: "image://swatch/" + modelData.color.slice(1) + "/" + String(Qt.rgba(Ui.strong.r, Ui.strong.g, Ui.strong.b, 0.4)).slice(1)
                                sourceSize.width: width
                                sourceSize.height: height
                                HoverHandler { id: uswHover; cursorShape: Qt.PointingHandCursor }
                                TapHandler { onTapped: backend.openLink("color:" + usw.modelData.color) } // (copies it, as a swatch in agent text does)
                                ToolTip.visible: uswHover.hovered
                                ToolTip.delay: 300
                                ToolTip.text: usw.modelData.color + "  ·  " + HexColors.css(usw.modelData.color) + "\n" + qsTr("Click to copy")
                                Accessible.role: Accessible.Button
                                Accessible.name: qsTr("Color %1, copy it").arg(usw.modelData.color)
                                Accessible.onPressAction: backend.openLink("color:" + usw.modelData.color)
                            }
                        }
                        ToolTip { // plain text: an artifact's title is never markup
                            id: linkTipBox
                            visible: userText.linkTip !== ""
                            delay: 500
                            text: userText.linkTip
                            contentItem: Text { text: linkTipBox.text; textFormat: Text.PlainText; font: linkTipBox.font; wrapMode: Text.Wrap; color: linkTipBox.Material.foreground }
                        }
                    }
                    // its @model tokens, coloured (a removed model's muted), and its artifact links;
                    // idle for a message without either
                    Mentions {
                        id: userMentions
                        objectName: "userMentions"
                        document: userRow.mentions.length > 0 || userRow.hasLinks || userRow.hasHash ? userText.textDocument : null
                        artifactLinks: userRow.hasLinks
                        linkChips: true
                        chipGap: userText.chipIcon + 4
                        linkMuted: Ui.muted
                        mentions: userRow.mentions
                        known: userRow.mentions.length > 0 ? backend.models.map(m => m.id) : []
                        checkKnown: backend.modelsLoaded
                        tint: Ui.accent
                        fill: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.16)
                        goneTint: Ui.muted
                        goneFill: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.14)
                        swatches: true // its hex colours' swatches
                        swatchRoom: userText.swatchSize + 5 // (2 px before it, 3 after)
                    }
                }
                Row { // sent by approving Operator's card
                    objectName: "viaOperatorRow"
                    anchors.right: parent.right
                    visible: userRow.viaOperator
                    spacing: 4
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: "headset"; size: 11; color: Ui.muted }
                    Text { textFormat: Text.PlainText; text: qsTr("via Operator"); color: Ui.muted; font.pixelSize: Ui.fontSmall - 1 }
                    Accessible.role: Accessible.StaticText
                    Accessible.name: qsTr("Sent through Operator, approved by you")
                }
                Row { // waiting for the agent's current step; Send now stops the step for it
                    objectName: "queuedRow"
                    anchors.right: parent.right
                    visible: userRow.queued
                    spacing: 8
                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 4
                        Icon { anchors.verticalCenter: parent.verticalCenter; name: "clock"; size: 11; color: Ui.muted }
                        Text { textFormat: Text.PlainText; text: qsTr("Queued"); color: Ui.muted; font.pixelSize: Ui.fontSmall - 1 }
                    }
                    Rectangle {
                        id: sendNow
                        objectName: "sendNowButton"
                        visible: msg.working && !msg.noLinks
                        anchors.verticalCenter: parent.verticalCenter
                        width: sendNowRow.implicitWidth + 16
                        height: 22
                        radius: height / 2
                        color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, sendNowHover.hovered ? 0.18 : 0.08)
                        border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.35)
                        Behavior on color { ColorAnimation { duration: Ui.fast } }
                        Row {
                            id: sendNowRow
                            anchors.centerIn: parent
                            spacing: 4
                            Icon { anchors.verticalCenter: parent.verticalCenter; name: "zap"; size: 11; color: Ui.accent }
                            Text { textFormat: Text.PlainText; text: qsTr("Send now"); color: Ui.accent; font.pixelSize: Ui.fontSmall - 1; font.weight: Font.Medium }
                        }
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Send now")
                        Accessible.description: qsTr("Stop the agent's current step so it reads your message now")
                        Accessible.onPressAction: backend.interrupt()
                        HoverHandler { id: sendNowHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: backend.interrupt() }
                        ToolTip.visible: sendNowHover.hovered
                        ToolTip.delay: 500
                        ToolTip.text: qsTr("Stop the agent's current step so it reads your message now (Ctrl+Enter when sending)")
                    }
                }
                Row { // it reached the busy agent with a tool result (live only: not stored)
                    anchors.right: parent.right
                    visible: msg.meta.delivered === true
                    spacing: 4
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: "check"; size: 11; color: Ui.muted }
                    Text { textFormat: Text.PlainText; text: qsTr("Reached the agent mid-task"); color: Ui.muted; font.pixelSize: Ui.fontSmall - 1 }
                }
            }
            // copy the message: shown on hover, beside the bubble
            HoverHandler { id: userHover }
            CopyButton {
                x: userCol.x + bubble.x - width - 6
                y: userCol.y + bubble.y + bubble.height - height - 2
                text: msg.text
                tip: qsTr("Copy message")
                opacity: msg.text !== "" && (userHover.hovered || hovered || copied) ? 1 : 0
                visible: opacity > 0
                Behavior on opacity { NumberAnimation { duration: Ui.fast } }
            }
        }
    }

    // ---- the agent answered a review comment ----
    Component {
        id: reviewReplyC
        ReviewReplyCard { meta: msg.meta; text: msg.text }
    }

    // ---- assistant (markdown with code blocks, streams with a caret) ----
    Component {
        id: assistantC
        Item {
            // the margin beside the answer holds its copy button; a narrow pane has none, so
            // a row under the answer is kept for it (always, so nothing moves on hover)
            readonly property bool inMargin: msg.colX >= 36
            implicitHeight: answer.implicitHeight + (inMargin ? 8 : 30)
            // Copy the whole answer (its markdown): shown on hover, beside its last line. The
            // hover area holds the answer rather than lying over it, so the answer still gets
            // the hover (its links' pointing hand).
            Item {
                width: parent.width + 40
                height: parent.height
                HoverHandler { id: answerHover }
                RichMessage {
                    id: answer
                    width: parent.width - 40
                    text: msg.text
                    noLinks: msg.noLinks
                    streaming: msg.streaming
                    stateKey: msg.ts > 0 ? "assistant/" + msg.ts : ""
                }
            }
            CopyButton {
                x: parent.inMargin ? parent.width + 6 : parent.width - width
                y: parent.height - height - (parent.inMargin ? 10 : 2)
                text: msg.text
                tip: qsTr("Copy message")
                opacity: !msg.streaming && (answerHover.hovered || hovered || copied) ? 1 : 0
                visible: opacity > 0
                Behavior on opacity { NumberAnimation { duration: Ui.fast } }
            }
        }
    }

    // ---- reasoning (collapsed by default) ----
    Component {
        id: reasoningC
        Item {
            id: rz
            property bool open: false
            implicitHeight: col.implicitHeight + 4
            Column {
                id: col
                width: parent.width
                spacing: 4
                Row {
                    spacing: 6
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: "chevron-right"; size: 14; color: Ui.muted; rotation: rz.open ? 90 : 0; Behavior on rotation { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } } }
                    Text {
                        textFormat: Text.PlainText
                        anchors.verticalCenter: parent.verticalCenter
                        text: msg.streaming ? qsTr("Thinking…") : qsTr("Thought")
                        color: Ui.muted; font.pixelSize: Ui.fontSmall; font.italic: true
                    }
                    Text {
                        textFormat: Text.PlainText
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !rz.open
                        width: col.width - 120
                        text: msg.text.slice(0, 600).replace(/\s+/g, " ").slice(0, 140) // (not the whole text)
                        color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.8)
                        font.pixelSize: Ui.fontSmall; font.italic: true
                        elide: Text.ElideRight
                    }
                }
                Loader { // laid out only when opened: a long thought costs nothing folded
                    active: rz.open
                    width: parent.width
                    sourceComponent: Component {
                        Text {
                            textFormat: Text.PlainText
                            leftPadding: 20
                            text: msg.text
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall + 1
                            font.italic: true
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }
            TapHandler { onTapped: rz.open = !rz.open }
            HoverHandler { cursorShape: Qt.PointingHandCursor }
        }
    }

    // ---- tool call (one line, expandable) ----
    Component {
        id: toolC
        Item {
            id: tc
            property bool open: false
            readonly property bool hasDetail: msg.detail !== "" // (read once: the output can be long)
            implicitHeight: tcol.implicitHeight
            Column {
                id: tcol
                width: parent.width
                spacing: 4
                Rectangle {
                    width: parent.width
                    height: 26
                    radius: Ui.smallRadius
                    color: tcHover.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.6) : "transparent"
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                    // laid out by hand (no RowLayout): a details view makes hundreds of these rows
                    Item {
                        id: tcState
                        readonly property bool busy: msg.status === "running" || msg.status === "pending" || msg.status === "in_progress"
                        x: 6; width: 14; height: 14
                        anchors.verticalCenter: parent.verticalCenter
                        Loader { anchors.centerIn: parent; active: tcState.busy; sourceComponent: Spinner { size: 12 } }
                        Icon {
                            anchors.centerIn: parent
                            visible: !tcState.busy
                            name: msg.status === "failed" ? "x" : "check"
                            size: 14
                            color: msg.status === "failed" ? Ui.bad : Ui.ok
                        }
                    }
                    Icon { x: 28; anchors.verticalCenter: parent.verticalCenter; name: Ui.toolIcon(msg.meta.toolKind); size: 14; color: Ui.muted }
                    Text {
                        textFormat: Text.PlainText
                        x: 50
                        width: parent.width - x - (tc.hasDetail ? 28 : 6)
                        anchors.verticalCenter: parent.verticalCenter
                        text: msg.title.replace(/^switchboard_/, "switchboard · ").replace(/\s*\n\s*/g, " ⏎ ")
                        color: Ui.text
                        font.pixelSize: Ui.fontSmall + 1
                        font.family: Ui.mono
                        maximumLineCount: 1
                        elide: Text.ElideRight
                    }
                    Icon { visible: tc.hasDetail; x: parent.width - 20; anchors.verticalCenter: parent.verticalCenter; name: "chevron-right"; size: 14; color: tcHover.hovered ? Ui.text : Ui.muted; rotation: tc.open ? 90 : 0; Behavior on rotation { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } } }
                    HoverHandler { id: tcHover; cursorShape: tc.hasDetail ? Qt.PointingHandCursor : Qt.ArrowCursor }
                    TapHandler { onTapped: if (tc.hasDetail) tc.open = !tc.open }
                }
                Loader { // the output (up to tens of KB) is laid out only when opened
                    active: tc.open
                    width: parent.width
                    sourceComponent: Component {
                        Rectangle {
                            width: parent ? parent.width : 0
                            height: Math.min(out.implicitHeight + 16, 320)
                            radius: Ui.smallRadius
                            color: Ui.sidebar
                            border.color: Ui.line
                            clip: true
                            Flickable {
                                anchors.fill: parent
                                anchors.margins: 8
                                contentHeight: out.implicitHeight
                                boundsBehavior: Flickable.StopAtBounds
                                ScrollBar.vertical: ScrollBar {}
                                TextEdit {
                                    id: out
                                    width: parent.width
                                    text: msg.detail
                                    color: Ui.text
                                    font.pixelSize: Ui.fontSmall
                                    font.family: Ui.mono
                                    wrapMode: Text.WrapAnywhere
                                    readOnly: true
                                    selectByMouse: true
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // ---- the agent's steps, folded (tidy view): live activity, then a one-line summary ----
    Component {
        id: workC
        Item {
            id: wk
            readonly property bool live: msg.status !== "done" && msg.isLast && msg.working
            readonly property var m: msg.meta || {}
            property double now: Date.now()
            // (not while its window is hidden or minimized; back in view, the time is right at once)
            Timer { running: wk.live && wk.Window.visibility !== Window.Hidden && wk.Window.visibility !== Window.Minimized; repeat: true; interval: 1000; triggeredOnStart: true; onTriggered: wk.now = Date.now() }
            function dur(ms) {
                const s = Math.max(0, Math.round(ms / 1000))
                return s < 60 ? qsTr("%1s").arg(s) : qsTr("%1m %2s").arg(Math.floor(s / 60)).arg(s % 60)
            }
            readonly property string elapsed: (m.start || 0) > 0 ? dur((live ? now : (m.end || 0)) - m.start) : ""
            // a shell command running now (CHAT-019): "Running <command> · 2m 10s", the time from
            // its start, by the server's clock (Backend::command)
            readonly property var cmd: live && !msg.noLinks ? backend.command : ({}) // (the open chat's: not Operator's row)
            readonly property bool cmdHere: live && !!cmd.id
            readonly property string cmdTime: cmdHere && cmd.since ? backend.commandTime(now) : "" // (cmd.since: read again when the command changes)
            function n(k, one, many) { return (k === 1 ? one : many).arg(k) }
            readonly property string summary: {
                const parts = []
                if (m.read) parts.push(n(m.read, qsTr("read %1 file"), qsTr("read %1 files")))
                if (m.search) parts.push(n(m.search, qsTr("%1 search"), qsTr("%1 searches")))
                if (m.execute) parts.push(n(m.execute, qsTr("ran %1 command"), qsTr("ran %1 commands")))
                if (m.edit) parts.push(n(m.edit, qsTr("edited %1 file"), qsTr("edited %1 files")))
                if (m.fetch) parts.push(n(m.fetch, qsTr("fetched %1 page"), qsTr("fetched %1 pages")))
                if (m.message) parts.push(n(m.message, qsTr("%1 message between agents"), qsTr("%1 messages between agents")))
                if (m.other) parts.push(parts.length ? n(m.other, qsTr("%1 more step"), qsTr("%1 more steps")) : n(m.other, qsTr("%1 step"), qsTr("%1 steps")))
                const timed = (m.start || 0) > 0 && (m.end || 0) - m.start >= 1000
                if (!parts.length)
                    return timed ? qsTr("Thought for %1").arg(elapsed) : qsTr("Thought")
                const s = parts.join(" · ")
                return s.charAt(0).toUpperCase() + s.slice(1) + (timed ? "  ·  " + elapsed : "")
            }
            // The agent's narration (lines it wrote between steps, ChatModel::foldText): the newest
            // as the row's caption; the row opens to all of them, in order between the steps.
            objectName: "workRow"
            readonly property string caption: m.caption || ""
            readonly property bool narrated: (m.notes || 0) > 0
            // opened: kept by the model (meta.open, ChatModel::setWorkOpen), so a rebuilt
            // transcript keeps it; a view without one keeps it here
            property bool openHere: false
            readonly property bool open: m.open !== undefined ? !!m.open : openHere
            function toggle() {
                const model = msg.ListView.view ? msg.ListView.view.model : null
                if (model && model.setWorkOpen)
                    model.setWorkOpen(msg.index, !open)
                else
                    openHere = !openHere
            }
            implicitHeight: 30 + (logLoader.item && open ? logLoader.item.implicitHeight + 6 : 0)
            // a new line of narration fades in (a line folded in live replaces a message)
            onCaptionChanged: if (caption !== "") captionIn.restart()
            NumberAnimation { id: captionIn; target: wk; property: "captionOpacity"; from: 0; to: 1; duration: Ui.slow; easing.type: Easing.OutCubic }
            property real captionOpacity: 1

            Item {
                id: head
                width: parent.width
                height: 30

                // live: what it is doing now (the agent's own words when it said any), with a
                // soft sweep underneath
                Row {
                    id: liveRow
                    anchors.verticalCenter: parent.verticalCenter
                    x: 4
                    width: parent.width - 8
                    spacing: 9
                    opacity: wk.live ? 1 : 0
                    visible: opacity > 0
                    Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                    Spinner { anchors.verticalCenter: parent.verticalCenter; size: 13; running: wk.live }
                    Item { // (a new line fades in: a text folded in live replaces its message)
                        anchors.verticalCenter: parent.verticalCenter
                        width: stageText.width
                        height: stageText.height
                        opacity: wk.caption !== "" ? wk.captionOpacity : 1
                        Text {
                            id: stageText
                            textFormat: Text.PlainText
                            // (room for the steps and time, and the chevron when it opens)
                            width: wk.caption !== "" ? Math.min(implicitWidth, Math.max(0, liveRow.width - liveMeta.implicitWidth - 64)) : implicitWidth
                            text: wk.caption !== "" ? wk.caption : wk.cmdHere ? wk.cmd.stage : (wk.m.stage || qsTr("Working"))
                            color: wk.caption !== "" ? Ui.text : Ui.strong
                            font.pixelSize: Ui.fontSmall + 1
                            font.weight: wk.caption !== "" ? Font.Normal : Font.Medium
                            elide: Text.ElideRight
                            SequentialAnimation on opacity {
                                running: wk.live
                                loops: Animation.Infinite
                                NumberAnimation { to: 0.55; duration: 900; easing.type: Easing.InOutSine }
                                NumberAnimation { to: 1; duration: 900; easing.type: Easing.InOutSine }
                            }
                        }
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        visible: wk.caption === ""
                        width: wk.cmdHere ? Math.min(implicitWidth, Math.max(0, parent.width - stageText.implicitWidth - cmdTimeText.implicitWidth - liveMeta.implicitWidth - 59))
                                          : Math.max(0, parent.width - stageText.implicitWidth - liveMeta.implicitWidth - 50)
                        text: (wk.cmdHere ? wk.cmd.subject : wk.m.subject) || ""
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                        font.family: Ui.mono
                        elide: Text.ElideRight
                    }
                    Text { // the command's time, right after it
                        id: cmdTimeText
                        objectName: "commandTime"
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        visible: wk.cmdHere && wk.caption === ""
                        width: visible ? implicitWidth : 0
                        text: "·  " + wk.cmdTime
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                        font.features: { "tnum": 1 }
                    }
                    Text {
                        id: liveMeta
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        // (with a caption, the step it's on goes here: "Running · 4 steps · 12s"; while a
                        // command runs, its time instead of the run's: "Running · 2m 10s · 4 steps")
                        text: wk.cmdHere ? (wk.caption !== "" ? wk.cmd.stage + "  ·  " + wk.cmdTime + (wk.m.steps ? "  ·  " : "") : "")
                                           + (wk.m.steps ? wk.n(wk.m.steps, qsTr("%1 step"), qsTr("%1 steps")) : "")
                              : (wk.caption !== "" && wk.m.stage ? wk.m.stage + "  ·  " : "")
                              + (wk.m.steps ? wk.n(wk.m.steps, qsTr("%1 step"), qsTr("%1 steps")) + "  ·  " : "") + wk.elapsed
                        color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.8)
                        font.pixelSize: Ui.fontSmall
                        font.features: { "tnum": 1 }
                    }
                }
                Item { // indeterminate sweep
                    anchors.bottom: parent.bottom
                    x: 4; width: parent.width - 8; height: 1.5
                    clip: true
                    opacity: wk.live ? 1 : 0
                    Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                    Rectangle {
                        width: parent.width * 0.3; height: parent.height
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0; color: "transparent" }
                            GradientStop { position: 0.5; color: Ui.accent }
                            GradientStop { position: 1; color: "transparent" }
                        }
                        NumberAnimation on x {
                            running: wk.live
                            loops: Animation.Infinite
                            from: -width; to: wk.width
                            duration: 1600
                            easing.type: Easing.InOutQuad
                        }
                    }
                }

                // done: one quiet line, and what the agent last said it was doing
                Rectangle { // (the row opens: a hover shows it can)
                    anchors.fill: parent
                    radius: Ui.smallRadius
                    visible: wk.narrated
                    color: headHover.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                }
                Row {
                    id: doneRow
                    anchors.verticalCenter: parent.verticalCenter
                    x: 6
                    width: parent.width - x - (wk.narrated ? 28 : 6)
                    spacing: 8
                    opacity: wk.live ? 0 : 1
                    visible: opacity > 0
                    Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 5; height: 5; radius: 2.5
                        color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.6)
                    }
                    Text {
                        id: summaryText
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: wk.summary
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall + 1
                    }
                    Text {
                        objectName: "workCaption"
                        anchors.verticalCenter: parent.verticalCenter
                        visible: wk.caption !== "" && !wk.open
                        width: Math.max(0, doneRow.width - summaryText.implicitWidth - 21)
                        textFormat: Text.PlainText
                        text: wk.caption
                        color: Ui.muted
                        opacity: 0.85 * wk.captionOpacity
                        font.pixelSize: Ui.fontSmall + 1
                        font.italic: true
                        elide: Text.ElideRight
                    }
                }
                Icon {
                    visible: wk.narrated
                    x: parent.width - 20
                    anchors.verticalCenter: parent.verticalCenter
                    name: "chevron-right"; size: 14
                    color: headHover.hovered ? Ui.text : Ui.muted
                    rotation: wk.open ? 90 : 0
                    Behavior on rotation { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                }
                HoverHandler { id: headHover; enabled: wk.narrated; cursorShape: Qt.PointingHandCursor }
                TapHandler { enabled: wk.narrated; onTapped: wk.toggle() }
                // (screen readers and the keyboard: the row says what ran and what the agent last
                // said, and opens like a button)
                activeFocusOnTab: wk.narrated
                Keys.onSpacePressed: if (wk.narrated) wk.toggle()
                Keys.onReturnPressed: if (wk.narrated) wk.toggle()
                Accessible.role: wk.narrated ? Accessible.Button : Accessible.StaticText
                // (the command without its time: a name that changed each second would be read out each second)
                Accessible.name: (wk.cmdHere ? (wk.cmd.stage + " " + wk.cmd.subject).trim() : wk.live ? (wk.m.stage || qsTr("Working")) : wk.summary)
                                 + (wk.caption !== "" ? ". " + wk.caption : "")
                // (Accessible.expandable/expanded need Qt 6.12 and the image runs 6.11.3: the row says its own state)
                Accessible.description: (wk.m.steps ? wk.n(wk.m.steps, qsTr("%1 step"), qsTr("%1 steps")) : "")
                                        + (wk.narrated ? (wk.open ? qsTr(", expanded") : qsTr(", collapsed")) : "")
                Accessible.onPressAction: if (wk.narrated) wk.toggle()
                Rectangle { // keyboard focus
                    anchors.fill: parent
                    radius: Ui.smallRadius
                    color: "transparent"
                    border.color: Ui.accent
                    border.width: 1
                    visible: parent.activeFocus
                }
            }

            // opened: the agent's lines (rendered, selectable, each with its copy button) in
            // order between its steps (made only when opened)
            Loader {
                id: logLoader
                y: 34
                x: 8
                width: parent.width - 8
                active: wk.open && wk.narrated
                visible: active
                sourceComponent: Component {
                    Column {
                        id: logCol
                        spacing: 2
                        // The log as the row's meta has it, kept in step rather than rebuilt: new
                        // entries are appended, and from the first one that changed (a step's
                        // stored call, a split) the rest is replaced, so the lines above keep
                        // their selection and hover while the agent works.
                        ListModel { id: logModel }
                        function sync() {
                            const log = wk.m.log || []
                            let i = 0
                            while (i < logModel.count && i < log.length && logModel.get(i).e === JSON.stringify(log[i]))
                                ++i
                            if (i < logModel.count)
                                logModel.remove(i, logModel.count - i)
                            for (let j = i; j < log.length; ++j)
                                logModel.append({ e: JSON.stringify(log[j]) })
                        }
                        Component.onCompleted: sync()
                        Connections { target: wk; function onMChanged() { logCol.sync() } }
                        Repeater {
                            model: logModel
                            // (a Loader each: a step makes three plain texts, a line its rich text)
                            delegate: Loader {
                                required property string e
                                width: parent ? parent.width : 0
                                property var entry: JSON.parse(e)
                                sourceComponent: entry.note !== undefined ? noteLine : stepLine
                            }
                        }
                        // a step: its kind's icon, what it did, on what
                        Component {
                            id: stepLine
                            Item {
                                implicitHeight: 20
                                Accessible.role: Accessible.StaticText
                                Accessible.name: (entry.stage || "") + (entry.subject ? " " + entry.subject : "")
                                Row {
                                    anchors.verticalCenter: parent.verticalCenter
                                    x: 8
                                    width: parent.width - 8
                                    spacing: 8
                                    Icon {
                                        anchors.verticalCenter: parent.verticalCenter
                                        name: entry.cat === "message" ? "messages-square" : Ui.toolIcon(entry.cat)
                                        size: 12
                                        color: Ui.muted
                                    }
                                    Text {
                                        id: stepStage
                                        anchors.verticalCenter: parent.verticalCenter
                                        textFormat: Text.PlainText
                                        text: entry.stage || ""
                                        color: Ui.muted
                                        font.pixelSize: Ui.fontSmall
                                    }
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        textFormat: Text.PlainText
                                        width: Math.max(0, parent.width - stepStage.implicitWidth - 36)
                                        text: entry.subject || ""
                                        color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.85)
                                        font.pixelSize: Ui.fontSmall
                                        font.family: Ui.mono
                                        elide: Text.ElideRight
                                    }
                                }
                            }
                        }
                        // a line of narration: the agent's words, as it wrote them (rendered,
                        // selectable, with its copy button on hover)
                        Component {
                            id: noteLine
                            Item {
                                implicitHeight: noteText.implicitHeight + 10
                                Rectangle {
                                    x: 2; y: 6
                                    width: 2; height: parent.height - 12
                                    radius: 1
                                    color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.5)
                                }
                                HoverHandler { id: noteHover }
                                TextEdit {
                                    id: noteText
                                    objectName: "narrationText"
                                    Accessible.name: entry.note
                                    Accessible.role: Accessible.StaticText
                                    x: 14; y: 5
                                    width: parent.width - 14 - 30
                                    readOnly: true
                                    selectByMouse: true
                                    textFormat: TextEdit.RichText
                                    wrapMode: TextEdit.Wrap
                                    text: (theme.accent, markdown.revision, markdown.renderCached(entry.note, Ui.fontSmall + 2, msg.noLinks))
                                    color: Ui.text
                                    selectionColor: Ui.selection
                                    onLinkActivated: (url) => msg.noLinks ? backend.openInAppLink(url) : backend.openLink(url)
                                    LinkCursor {}
                                }
                                CopyButton {
                                    x: parent.width - width
                                    y: 2
                                    text: entry.note
                                    tip: qsTr("Copy message")
                                    opacity: noteHover.hovered || hovered || copied ? 1 : 0
                                    visible: opacity > 0
                                    Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // ---- a helper the agent started: its state and progress, live; opens its chat ----
    Component {
        id: helperC
        Rectangle {
            id: hc
            readonly property var info: (backend.helperRev, backend.helper(msg.meta.thread || ""))
            readonly property bool busy: info.state === "working"
            readonly property bool needsYou: info.state === "needs"
            readonly property real progress: info.total > 0 ? info.done / info.total : 0
            implicitHeight: hcol.implicitHeight + 24
            radius: 12
            color: hHover.hovered ? Ui.raised : Ui.surface
            border.color: needsYou ? Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.6)
                        : busy ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.45) : Ui.line
            Behavior on color { ColorAnimation { duration: Ui.fast } }
            Behavior on border.color { ColorAnimation { duration: Ui.normal } }

            Column {
                id: hcol
                x: 14; y: 12
                width: parent.width - 28
                spacing: 8
                RowLayout {
                    width: parent.width
                    spacing: 9
                    Rectangle { // avatar
                        implicitWidth: 26; implicitHeight: 26; radius: 8
                        color: Qt.rgba(Ui.agent.r, Ui.agent.g, Ui.agent.b, 0.16)
                        Icon { anchors.centerIn: parent; name: "bot"; size: 16; color: Ui.agent }
                    }
                    Column {
                        Layout.fillWidth: true
                        spacing: 1
                        Text {
                            width: parent.width
                            textFormat: Text.PlainText
                            text: hc.info.title || msg.title
                            color: Ui.strong
                            font.pixelSize: Ui.fontBody
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                        Text {
                            width: parent.width
                            textFormat: Text.PlainText
                            // the model it runs on, and its price per million tokens in/out ("$4/$20/M")
                            text: Ui.agentLabel(msg.meta.role || "") + (msg.meta.model ? "  ·  " + backend.modelLabel(msg.meta.model) : "")
                                  + (msg.meta.price ? "  ·  " + String(msg.meta.price).replace(" per M tokens", "/M") : "")
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall
                            elide: Text.ElideRight
                        }
                    }
                    Chip { // it was given the user's permission with its task
                        visible: !!msg.meta.grant
                        text: qsTr("%1 allowed").arg(msg.meta.grant || "")
                        icon: "git-branch"
                        tint: Ui.warn
                        tip: qsTr("Your message allowed this, so it happens without asking (on this agent's own branch only)")
                        Layout.alignment: Qt.AlignTop
                        Layout.topMargin: 4
                    }
                    AgentState { agentState: hc.info.state || "idle"; Layout.alignment: Qt.AlignTop | Qt.AlignRight; Layout.preferredWidth: implicitWidth; Layout.topMargin: 4 }
                    ResourceKinds { summary: hc.info.resources || []; Layout.alignment: Qt.AlignTop | Qt.AlignRight; Layout.topMargin: 7 } // what it runs beside it
                }
                Text { // the task, briefly
                    width: parent.width
                    textFormat: Text.PlainText
                    text: msg.detail
                    visible: text !== ""
                    color: Ui.text
                    font.pixelSize: Ui.fontSmall + 1
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    lineHeight: 1.1
                }
                Column { // progress through its todo list
                    width: parent.width
                    spacing: 6
                    visible: hc.info.total > 0
                    Rectangle {
                        width: parent.width; height: 4; radius: 2
                        color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.18)
                        Rectangle {
                            height: parent.height; radius: 2
                            width: parent.width * hc.progress
                            color: hc.progress >= 1 ? Ui.ok : Ui.accent
                            Behavior on width { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } }
                            Behavior on color { ColorAnimation { duration: Ui.slow } }
                        }
                    }
                    RowLayout {
                        width: parent.width
                        spacing: 8
                        Text {
                            textFormat: Text.PlainText
                            text: qsTr("%1 / %2").arg(hc.info.done).arg(hc.info.total)
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall
                            font.features: { "tnum": 1 }
                        }
                        Icon { visible: !!hc.info.current; name: "chevron-right"; size: 14; color: Ui.muted; Layout.rightMargin: -5 }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: hc.info.current ? hc.info.current : hc.progress >= 1 ? qsTr("All steps done") : ""
                            color: hc.info.current ? Ui.text : Ui.ok
                            font.pixelSize: Ui.fontSmall
                            elide: Text.ElideRight
                        }
                    }
                }
                Row { // what it is doing this moment
                    width: parent.width
                    spacing: 7
                    visible: hc.busy && (hc.info.stage || "") !== ""
                    Spinner { anchors.verticalCenter: parent.verticalCenter; size: 11; running: parent.visible }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 20
                        textFormat: Text.PlainText
                        text: (hc.info.stage || "") + (hc.info.subject ? "  " + hc.info.subject : "")
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                        elide: Text.ElideRight
                    }
                }
                Row {
                    visible: (msg.status === "reported" || msg.status === "done") && !hc.busy
                    spacing: 5
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: "circle-check"; size: 14; color: Ui.ok }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: msg.status === "done" ? qsTr("Done · container and files freed") : qsTr("Reported back")
                        color: Ui.ok
                        font.pixelSize: Ui.fontSmall
                    }
                }
            }
            Row { // actions, on hover
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: 10
                spacing: 14
                opacity: hHover.hovered ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                Row {
                    visible: !hc.busy && msg.status !== "done"
                    spacing: 4
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: "check"; size: 14; color: doneHover.hovered ? Ui.ok : Ui.muted }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: qsTr("Mark done")
                        color: doneHover.hovered ? Ui.ok : Ui.muted
                        font.pixelSize: Ui.fontSmall
                    }
                    HoverHandler { id: doneHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: msg.markDone(msg.meta.thread, hc.info.title || msg.title) }
                }
            }
            HoverHandler { id: hHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: if (msg.meta.thread && !doneHover.hovered) msg.openThread(msg.meta.thread) }
        }
    }

    // ---- a consult agent this chat asked (@model): its state, live; opens its chat ----
    Component {
        id: consultC
        Rectangle {
            id: cc
            readonly property var info: (backend.helperRev, backend.helper(msg.meta.thread || ""))
            readonly property string phase: msg.status || "handover" // handover, working, reported, ended
            readonly property bool ended: phase === "ended"
            readonly property bool busy: !ended && info.state === "working"
            readonly property bool needsYou: !ended && info.state === "needs"
            readonly property string outcome: msg.meta.outcome || ""
            readonly property var files: (msg.meta.edited || []).concat(msg.meta.ran || [])
            // its end not confirmed yet (left < 0): Switchboard keeps trying, and a later event says so
            readonly property string freed: msg.meta.left !== undefined && msg.meta.left < 0 ? qsTr("not confirmed it all stopped yet") : qsTr("everything of it freed")
            implicitHeight: ccol.implicitHeight + 24
            radius: 12
            color: cHover.hovered ? Ui.raised : Ui.surface
            border.color: needsYou ? Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.6)
                        : busy || phase === "handover" ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.45) : Ui.line
            Behavior on color { ColorAnimation { duration: Ui.fast } }
            Behavior on border.color { ColorAnimation { duration: Ui.normal } }

            Column {
                id: ccol
                x: 14; y: 12
                width: parent.width - 28
                spacing: 8
                RowLayout {
                    width: parent.width
                    spacing: 9
                    Rectangle { // avatar
                        implicitWidth: 26; implicitHeight: 26; radius: 8
                        color: Qt.rgba(Ui.agent.r, Ui.agent.g, Ui.agent.b, 0.16)
                        Icon { anchors.centerIn: parent; name: "messages-square"; size: 16; color: Ui.agent }
                    }
                    Column {
                        Layout.fillWidth: true
                        spacing: 1
                        Text {
                            width: parent.width
                            textFormat: Text.PlainText
                            text: cc.info.title || msg.title || qsTr("Consult agent")
                            color: Ui.strong
                            font.pixelSize: Ui.fontBody
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                        Text {
                            width: parent.width
                            textFormat: Text.PlainText
                            text: qsTr("Consult agent") + (msg.meta.model ? "  ·  " + backend.modelLabel(msg.meta.model) : msg.meta.label ? "  ·  " + msg.meta.label : "")
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall
                            elide: Text.ElideRight
                        }
                    }
                    AgentState {
                        visible: !cc.ended && cc.phase !== "handover"
                        agentState: cc.info.state || "idle"
                        Layout.alignment: Qt.AlignTop | Qt.AlignRight
                        Layout.preferredWidth: implicitWidth
                        Layout.topMargin: 4
                    }
                }
                Row { // waiting for this chat's handover, or started on Switchboard's record
                    width: parent.width
                    spacing: 7
                    visible: cc.phase === "handover" || msg.meta.handover === "record"
                    Spinner { visible: cc.phase === "handover"; anchors.verticalCenter: parent.verticalCenter; size: 11; running: visible }
                    Icon { visible: cc.phase !== "handover"; anchors.verticalCenter: parent.verticalCenter; name: "info"; size: 14; color: Ui.muted }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 20
                        textFormat: Text.PlainText
                        text: cc.phase === "handover" ? qsTr("Waiting for this chat to hand it over")
                                                      : qsTr("Started on Switchboard's record of this chat: %1").arg(msg.meta.why || qsTr("no handover"))
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                        wrapMode: Text.Wrap
                    }
                }
                Row { // what it is doing this moment
                    width: parent.width
                    spacing: 7
                    visible: cc.busy && (cc.info.stage || "") !== ""
                    Spinner { anchors.verticalCenter: parent.verticalCenter; size: 11; running: parent.visible }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 20
                        textFormat: Text.PlainText
                        text: (cc.info.stage || "") + (cc.info.subject ? "  " + cc.info.subject : "")
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                        elide: Text.ElideRight
                    }
                }
                Text { // the files it changed (from its report, or when it ended)
                    width: parent.width
                    visible: cc.files.length > 0
                    textFormat: Text.PlainText
                    text: qsTr("Changed: %1").arg(cc.files.slice(0, 6).join(", ") + (cc.files.length > 6 ? qsTr(" and %1 more").arg(cc.files.length - 6) : ""))
                    color: Ui.text
                    font.pixelSize: Ui.fontSmall
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                }
                Row {
                    visible: cc.phase === "reported" || cc.ended
                    spacing: 5
                    readonly property bool good: cc.phase === "reported" || cc.outcome === "finished"
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: parent.good ? "circle-check" : "circle-x"; size: 14; color: parent.good ? Ui.ok : Ui.warn }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: !cc.ended ? qsTr("Reported back")
                            : cc.outcome === "finished" ? qsTr("Reported back · ended, %1").arg(cc.freed)
                            : qsTr("Ended%1 · %2").arg(msg.meta.why ? ": " + msg.meta.why : "").arg(cc.freed)
                        color: parent.good ? Ui.ok : Ui.warn
                        font.pixelSize: Ui.fontSmall
                        width: Math.min(implicitWidth, ccol.width - 20)
                        elide: Text.ElideRight
                    }
                }
                Row { // the chat acted on its report
                    visible: !!msg.meta.ack
                    spacing: 5
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: "check"; size: 14; color: Ui.muted }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: (msg.meta.ack === "adopted" ? qsTr("Adopted") : msg.meta.ack === "partly" ? qsTr("Partly adopted") : qsTr("Declined"))
                              + (msg.meta.ackNote ? ": " + msg.meta.ackNote : "")
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                        width: Math.min(implicitWidth, ccol.width - 20)
                        elide: Text.ElideRight
                    }
                }
                Row { // End and Open, always there while it runs (as on Android); a click on the card opens it too
                    id: cButtons
                    visible: !cc.ended
                    spacing: 8
                    topPadding: 2
                    PrimaryButton {
                        objectName: "consultEnd"
                        text: qsTr("End"); icon: "square"; quiet: true; implicitHeight: 28
                        onClicked: msg.endConsult(msg.meta.thread)
                    }
                    PrimaryButton {
                        objectName: "consultOpen"
                        text: qsTr("Open"); trailingIcon: "arrow-right"; quiet: true; flat: true; implicitHeight: 28
                        onClicked: if (msg.meta.thread) msg.openThread(msg.meta.thread)
                    }
                }
            }
            HoverHandler { id: cHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { // the card opens the consult; a click on its buttons is theirs alone
                onTapped: (point) => {
                    if (cButtons.visible && cButtons.contains(cButtons.mapFromItem(cc, point.position)))
                        return
                    if (msg.meta.thread)
                        msg.openThread(msg.meta.thread)
                }
            }
        }
    }

    // ---- agent-to-agent message ----
    Component {
        id: agentC
        Column {
            spacing: 4
            Rectangle {
                id: ac
                property bool open: msg.text.length < 400
                width: parent.width
                height: acol.implicitHeight + 18
                radius: Ui.radius
                color: Qt.rgba(Ui.agent.r, Ui.agent.g, Ui.agent.b, 0.07)
                border.color: Qt.rgba(Ui.agent.r, Ui.agent.g, Ui.agent.b, 0.35)
                Column {
                    id: acol
                    x: 12; y: 9
                    width: parent.width - 24
                    spacing: 4
                    Row {
                        spacing: 8
                        Icon { anchors.verticalCenter: parent.verticalCenter; name: "messages-square"; size: 14; color: Ui.agent }
                        Text {
                            textFormat: Text.PlainText
                            anchors.verticalCenter: parent.verticalCenter
                            // who wrote to whom, by name
                            text: (backend.helperRev, backend.helper(msg.meta.from || "").title || msg.meta.from || "") + "  →  " + (backend.helper(msg.meta.to || "").title || msg.meta.to || "")
                                  + (msg.status === "report" ? qsTr("  ·  report") : "")
                            color: Ui.agent
                            font.pixelSize: Ui.fontSmall
                            font.weight: Font.Medium
                        }
                    }
                    // a report's run line: Switchboard's record of what the agent ran after its last
                    // file change, apart from the agent's words (always shown, even collapsed)
                    RowLayout {
                        objectName: "runLine"
                        visible: (msg.meta.run_line || "") !== ""
                        width: parent.width
                        spacing: 6
                        Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 2; name: "square-terminal"; size: 13; color: Ui.muted }
                        Text {
                            Layout.fillWidth: true
                            text: (theme.accent, markdown.revision, markdown.renderCached(msg.meta.run_line || "", Ui.fontSmall))
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall
                            wrapMode: Text.Wrap
                            textFormat: Text.RichText
                        }
                    }
                    // the user's files that went with it (Switchboard passed them on: the agent
                    // named them), apart from the agent's words
                    RowLayout {
                        objectName: "handedFiles"
                        visible: (msg.meta.files || []).length > 0
                        width: parent.width
                        spacing: 6
                        Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 2; name: "paperclip"; size: 13; color: Ui.muted }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: qsTr("With %1").arg((msg.meta.files || []).join(", "))
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall
                            wrapMode: Text.Wrap
                        }
                    }
                    Text {
                        width: parent.width
                        // collapsed, only the start is typeset
                        text: (theme.accent, markdown.revision, markdown.renderCached(ac.open ? msg.text : msg.text.slice(0, 600), Ui.fontBody, msg.noLinks))
                        color: Ui.text
                        font.pixelSize: Ui.fontBody
                        wrapMode: Text.Wrap
                        maximumLineCount: ac.open ? 10000 : 4
                        elide: Text.ElideRight
                        textFormat: Text.RichText
                        onLinkActivated: (link) => msg.noLinks ? backend.openInAppLink(link) : backend.openLink(link)
                        LinkCursor {}
                    }
                }
                TapHandler { onTapped: ac.open = !ac.open }
            }
            SaidAfterLine { width: parent.width; said: msg.meta.said_after || "" } // (the chat's own report)
        }
    }

    // ---- system line ----
    // (a chat waiting for its model: muted, the whole message wrapped; a Send now waiting for the
    // agent's command: Interrupt anyway after it while its messages wait and the chat works)
    Component {
        id: systemC
        Item {
            id: sys
            readonly property bool deferred: msg.meta.icon === "deferred"
            property bool interrupting: false
            implicitHeight: srow.implicitHeight + 4
            RowLayout {
                id: srow
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(implicitWidth, parent.width)
                spacing: 8
                Item { // the line's icon, or a small dot
                    implicitWidth: 13; implicitHeight: 13
                    Layout.alignment: Qt.AlignTop
                    Layout.topMargin: 1
                    readonly property string iconName: ({ spawn: "plus", done: "check", memory: "pencil", handoff: "arrow-left-right",
                                                          answer: "corner-down-left", warning: "triangle-alert", delete: "trash-2", relay: "split", skill: "wand-sparkles", plug: "plug",
                                                          effort: "gauge", clear: "eraser", refresh: "refresh-cw", timer: "alarm-clock", interrupt: "zap", started: "clock",
                                                          unplug: "unplug", deferred: "clock", stop: "square",
                                                          resource: Res.kindIcon(msg.meta.kind || "") })[msg.meta.icon] || ""
                    readonly property color tint: msg.meta.icon === "done" ? Ui.ok : msg.meta.icon === "warning" ? Ui.warn : msg.meta.icon === "unplug" ? Ui.muted : Ui.accent
                    Icon { anchors.centerIn: parent; visible: parent.iconName !== ""; name: parent.iconName; size: 13; color: parent.tint }
                    Rectangle { anchors.centerIn: parent; visible: parent.iconName === ""; width: 4; height: 4; radius: 2; color: parent.tint }
                }
                Text {
                    textFormat: Text.PlainText
                    text: msg.title + (msg.detail ? " — " + msg.detail : "")
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                    wrapMode: msg.meta.wrap ? Text.Wrap : Text.NoWrap
                    elide: msg.meta.wrap ? Text.ElideNone : Text.ElideRight
                    Layout.maximumWidth: msg.colW - 40 - (anyway.visible ? anyway.implicitWidth + 8 : 0)
                    font.underline: sysHover.hovered && msg.meta.thread !== undefined
                }
                Text { // Interrupt anyway: ends the command too
                    id: anyway
                    objectName: "interruptAnyway"
                    visible: sys.deferred && !!msg.meta.waiting && msg.working && !msg.noLinks
                    textFormat: Text.PlainText
                    text: qsTr("Interrupt anyway")
                    color: sys.interrupting ? Ui.muted : Ui.accent
                    font.pixelSize: Ui.fontSmall
                    font.weight: Font.Medium
                    font.underline: anywayHover.hovered && !sys.interrupting
                    activeFocusOnTab: visible
                    function go() {
                        if (sys.interrupting)
                            return
                        sys.interrupting = true
                        backend.interrupt(true, () => sys.interrupting = false)
                    }
                    Keys.onSpacePressed: go()
                    Keys.onReturnPressed: go()
                    Accessible.role: Accessible.Link
                    Accessible.name: text
                    Accessible.description: qsTr("Stop the agent's command now so it reads your message")
                    Accessible.onPressAction: go()
                    HoverHandler { id: anywayHover; cursorShape: sys.interrupting ? Qt.ArrowCursor : Qt.PointingHandCursor }
                    TapHandler { onTapped: anyway.go() }
                    ToolTip.visible: anywayHover.hovered
                    ToolTip.delay: 600
                    ToolTip.text: qsTr("Stop the agent's command now so it reads your message")
                    Rectangle { // keyboard focus
                        anchors.fill: parent
                        anchors.margins: -2
                        radius: 3
                        color: "transparent"
                        border.color: Ui.accent
                        border.width: 1
                        visible: parent.activeFocus
                    }
                }
            }
            HoverHandler { id: sysHover; cursorShape: msg.meta.thread ? Qt.PointingHandCursor : Qt.ArrowCursor }
            TapHandler { onTapped: if (msg.meta.thread) msg.openThread(msg.meta.thread) }
        }
    }

    // ---- memory tidy: what it did (opens its chat), its report, and Revert ----
    Component {
        id: tidyC
        Column {
            id: tc
            property bool open: false
            property bool reverting: false
            property string err: ""
            spacing: 6
            Item {
                width: parent.width
                implicitHeight: trow.implicitHeight + 4
                RowLayout {
                    id: trow
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.min(implicitWidth, parent.width)
                    spacing: 8
                    Icon { // (rules are the user's: a tidy changing them is a warning)
                        name: msg.meta.rules_changed ? "triangle-alert" : "sparkles"; size: 14
                        color: msg.status === "reverted" ? Ui.muted : msg.meta.rules_changed ? Ui.warn : Ui.accent
                    }
                    Text {
                        textFormat: Text.PlainText
                        text: msg.title
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                        font.strikeout: msg.status === "reverted"
                        font.underline: titleHover.hovered
                        elide: Text.ElideRight
                        Layout.maximumWidth: msg.colW - 200
                        HoverHandler { id: titleHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: msg.openThread(msg.meta.child) }
                        ToolTip.visible: titleHover.hovered
                        ToolTip.delay: 600
                        ToolTip.text: qsTr("Open the tidy's chat")
                    }
                    IconButton {
                        visible: !!msg.detail
                        implicitWidth: 22; implicitHeight: 22
                        icon: "chevron-right"; iconSize: 14
                        tip: tc.open ? qsTr("Hide what changed") : qsTr("Show what changed")
                        rotation: tc.open ? 90 : 0
                        Behavior on rotation { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                        onClicked: tc.open = !tc.open
                    }
                    ConfirmButton {
                        visible: msg.status === "done"
                        implicitHeight: 24
                        icon: "undo-2"
                        text: qsTr("Revert")
                        confirmText: qsTr("Undo the whole tidy?")
                        busy: tc.reverting
                        onConfirmed: {
                            tc.reverting = true
                            tc.err = ""
                            backend.request("POST", "/projects/" + backend.projectId + "/memory/revert", { commits: msg.meta.commits }, (e) => {
                                tc.reverting = false
                                tc.err = e || "" // done: the memory_reverted event marks this line
                            })
                        }
                    }
                    Row {
                        visible: msg.status === "reverted"
                        spacing: 4
                        Icon { anchors.verticalCenter: parent.verticalCenter; name: "undo-2"; size: 12; color: Ui.muted }
                        Text { textFormat: Text.PlainText; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Reverted"); color: Ui.muted; font.pixelSize: Ui.fontSmall }
                    }
                }
            }
            Text {
                textFormat: Text.PlainText
                visible: tc.err !== ""
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: tc.err
                color: Ui.bad
                font.pixelSize: Ui.fontSmall
                wrapMode: Text.Wrap
            }
            Rectangle { // what changed, as git shows it, then the tidy's own report
                visible: tc.open && !!msg.detail
                width: parent.width
                implicitHeight: diffCol.implicitHeight + 24
                radius: Math.max(Ui.radius, 10)
                color: Ui.surface
                border.color: Ui.line
                Column {
                    id: diffCol
                    x: 14; y: 12
                    width: parent.width - 28
                    spacing: 1
                    Repeater {
                        model: tc.open ? (msg.detail || "").split("\n") : []
                        delegate: Text {
                            required property string modelData
                            width: diffCol.width
                            textFormat: Text.PlainText
                            text: modelData
                            wrapMode: Text.WrapAnywhere
                            font.family: Ui.mono
                            font.pixelSize: Ui.fontSmall
                            // added and removed lines in the theme's colours; git's headers quiet
                            readonly property bool header: /^(diff |index |--- |\+\+\+ |new file|deleted file)/.test(modelData)
                            color: header ? Ui.muted : modelData.startsWith("@@") ? Ui.link
                                 : modelData.startsWith("+") ? Ui.ok : modelData.startsWith("-") ? Ui.bad : Ui.text
                        }
                    }
                    Item { width: 1; height: 8; visible: !!msg.meta.summary }
                    Text {
                        visible: !!msg.meta.summary
                        width: diffCol.width
                        textFormat: Text.PlainText
                        text: qsTr("The tidy's report: %1").arg(msg.meta.summary || "")
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                        wrapMode: Text.Wrap
                    }
                }
            }
        }
    }

    // ---- compaction: the agent summarised the conversation to free context ----
    Component {
        id: compactionC
        Column {
            id: cc
            property bool open: false
            spacing: 6
            Item { // one line: a rule, a pill with what happened and its stats, a rule
                width: parent.width
                implicitHeight: pill.height + 4
                Rectangle { anchors.verticalCenter: parent.verticalCenter; x: 0; width: Math.max(0, pill.x - 12); height: 1; color: Ui.line }
                Rectangle { anchors.verticalCenter: parent.verticalCenter; x: pill.x + pill.width + 12; width: Math.max(0, parent.width - x); height: 1; color: Ui.line }
                Rectangle {
                    id: pill
                    anchors.centerIn: parent
                    width: crow.implicitWidth + 24
                    height: crow.implicitHeight + 10
                    radius: height / 2
                    color: ch.hovered && msg.detail ? Ui.surface : "transparent"
                    border.color: Ui.line
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                    Row {
                        id: crow
                        anchors.centerIn: parent
                        spacing: 7
                        Icon { anchors.verticalCenter: parent.verticalCenter; name: "fold-vertical"; size: 13; color: Ui.accent }
                        Text { textFormat: Text.PlainText; anchors.verticalCenter: parent.verticalCenter; text: msg.title; color: Ui.text; font.pixelSize: Ui.fontSmall; font.weight: Font.DemiBold }
                        Text { textFormat: Text.PlainText; anchors.verticalCenter: parent.verticalCenter; visible: !!msg.text; text: "· " + msg.text; color: Ui.muted; font.pixelSize: Ui.fontSmall }
                        Icon { anchors.verticalCenter: parent.verticalCenter; visible: !!msg.detail; name: "chevron-right"; size: 13; color: Ui.muted; rotation: cc.open ? 90 : 0; Behavior on rotation { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } } }
                    }
                    HoverHandler { id: ch; cursorShape: msg.detail ? Qt.PointingHandCursor : Qt.ArrowCursor }
                    TapHandler { onTapped: cc.open = !cc.open }
                }
            }
            Rectangle {
                visible: cc.open && !!msg.detail
                width: parent.width
                implicitHeight: sumText.implicitHeight + 24
                radius: Math.max(Ui.radius, 10)
                color: Ui.surface
                border.color: Ui.line
                Text {
                    id: sumText
                    x: 14; y: 12
                    width: parent.width - 28
                    text: cc.open ? (theme.accent, markdown.revision, markdown.renderCached(msg.detail || "", Ui.fontSmall + 1, msg.noLinks)) : ""
                    textFormat: Text.RichText
                    wrapMode: Text.Wrap
                    color: Ui.text
                    font.pixelSize: Ui.fontSmall + 1
                    onLinkActivated: (link) => msg.noLinks ? backend.openInAppLink(link) : backend.openLink(link)
                    LinkCursor {}
                }
            }
        }
    }

    // ---- media: images inline, video with a player, anything else as a file chip ----
    Component {
        id: mediaC
        Column {
            id: mediaRow
            spacing: 6
            readonly property string mime: msg.meta.mime || ""
            AttachmentGrid { // a picture: a thumbnail with its caption under it (click: full size)
                visible: Ui.isImage(mime)
                alignLeft: true
                labelled: true
                items: Ui.isImage(mime) ? [{ sha: msg.meta.sha, name: msg.title, mime: mime, size: msg.meta.size, caption: msg.text,
                                    w: msg.meta.w, h: msg.meta.h }] : []
                maxWidth: msg.colW
                onOpenImage: (items, index) => msg.openImage(items, index)
                onSaveImage: (item) => msg.saveImage(item)
            }
            Loader { // a video: plays in place, on a tap
                active: Ui.isVideo(mime)
                visible: active
                sourceComponent: VideoPlayer {
                    sha: msg.meta.sha
                    name: msg.title
                    mime: mediaRow.mime
                    poster: msg.meta.poster || null
                    maxWidth: msg.colW
                    onEnlargeRequested: (v) => msg.openImage([Object.assign({ caption: msg.text }, v)], 0)
                    onDownloadRequested: (v) => msg.saveImage(v)
                }
            }
            Loader { // a document with a preview: its first page, a click for the page viewer
                active: !!msg.meta.preview && typeof msg.meta.preview === "object" && !Ui.isImage(mime) && !Ui.isVideo(mime)
                visible: active
                sourceComponent: DocumentCard {
                    file: Object.assign({}, msg.meta, { name: msg.title, agentFile: true })
                    maxWidth: Math.min(260, msg.colW)
                    onOpenDocument: (doc) => msg.openDocument(doc)
                }
            }
            Rectangle { // any other file (SVG too: it's markup, and an agent made it): a chip that opens it
                visible: !Ui.isImage(mime) && !Ui.isVideo(mime) && !(!!msg.meta.preview && typeof msg.meta.preview === "object")
                implicitWidth: fileRow.implicitWidth + 20
                implicitHeight: 28
                radius: Math.max(Ui.smallRadius, 6)
                color: Qt.rgba(Ui.link.r, Ui.link.g, Ui.link.b, fileHover.hovered ? 0.24 : 0.14)
                Behavior on color { ColorAnimation { duration: Ui.fast } }
                Row {
                    id: fileRow
                    anchors.centerIn: parent
                    spacing: 6
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: "file"; size: 14; color: Ui.link }
                    Text { anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText; text: msg.title; color: Ui.link; font.pixelSize: Ui.fontSmall + 1; elide: Text.ElideMiddle; width: Math.min(implicitWidth, msg.colW - 60) }
                }
                HoverHandler { id: fileHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: backend.openBlob(msg.meta.sha, msg.title) }
            }
            Text { // (a picture's caption is under its thumbnail)
                textFormat: Text.PlainText
                visible: msg.text !== "" && !Ui.isImage(mime)
                text: msg.text
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
                width: msg.colW
                wrapMode: Text.Wrap
            }
        }
    }

    // ---- a run of the agent's pictures and videos: one block of uniform tiles ----
    // Two or more media events with nothing between them (ChatModel merges them): the tiles are
    // uniform squares, a click opens the viewer on that item (a video on its player), and past
    // the cap a "+N" tile opens it on the first hidden one. Captions live in the viewer.
    Component {
        id: mediaGroupC
        MediaGroup {
            items: msg.meta.items || []
            maxWidth: msg.colW
            onOpenImage: (items, index) => msg.openImage(items, index)
            onSaveImage: (item) => msg.saveImage(item)
        }
    }

    // ---- a helper's files, shown in the main chat: "Screenshots from <helper>" over a grid ----
    // Pictures (PNG, JPEG, GIF, WebP, BMP) tile and open in the lightbox, videos play in place;
    // anything else (SVG included) is a file card that opens it. The helper's own chat shows them as usual.
    Component {
        id: helperMediaC
        Column {
            id: hm
            readonly property var files: msg.meta.items || []
            readonly property string from: msg.meta.from || ""
            readonly property var info: (backend.helperRev, backend.helper(from))
            readonly property string who: info.title || msg.meta.title || msg.meta.role || from
            readonly property bool allPictures: files.every((f) => Ui.isImage(f.mime))
            readonly property bool allVideos: files.every((f) => Ui.isVideo(f.mime))
            // (a picture's or video's caption is under it in the grid; other files' captions are listed)
            readonly property var captions: files.filter((f) => (f.caption || "") !== "" && !Ui.isImage(f.mime) && !Ui.isVideo(f.mime))
            spacing: 8
            Row {
                spacing: 7
                Rectangle { // the helper's avatar, as on its card
                    width: 20; height: 20; radius: 6
                    anchors.verticalCenter: parent.verticalCenter
                    color: Qt.rgba(Ui.agent.r, Ui.agent.g, Ui.agent.b, 0.16)
                    Icon { anchors.centerIn: parent; name: "bot"; size: 13; color: Ui.agent }
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: (hm.allPictures ? (hm.files.length === 1 ? qsTr("Screenshot from %1") : qsTr("Screenshots from %1"))
                           : hm.allVideos ? (hm.files.length === 1 ? qsTr("Video from %1") : qsTr("Videos from %1"))
                                          : (hm.files.length === 1 ? qsTr("File from %1") : qsTr("Files from %1"))).arg(hm.who)
                    color: whoHover.hovered ? Ui.link : Ui.muted
                    font.pixelSize: Ui.fontSmall + 1
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                    width: Math.min(implicitWidth, msg.colW - 60)
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                    HoverHandler { id: whoHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: if (hm.from) msg.openThread(hm.from) }
                }
            }
            AttachmentGrid {
                alignLeft: true
                items: hm.files
                labelled: true
                maxWidth: Math.min(msg.colW, 520)
                onOpenImage: (items, index) => msg.openImage(items, index)
                onOpenDocument: (doc) => msg.openDocument(doc)
                onSaveImage: (item) => msg.saveImage(item)
            }
            Repeater { // what the helper said about each file
                model: hm.captions
                delegate: Text {
                    required property var modelData
                    textFormat: Text.PlainText
                    text: hm.files.length > 1 ? modelData.name + ": " + modelData.caption : modelData.caption
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                    width: msg.colW
                    wrapMode: Text.Wrap
                }
            }
        }
    }

    // ---- artifact card ----
    // a video the agent made: its poster, a click opens the viewer (VideoCard.qml)
    Component {
        id: videoArtifactC
        Item {
            implicitHeight: videoCard.implicitHeight
            VideoCard {
                id: videoCard
                artifactId: msg.meta.id || ""
                version: msg.meta.version || 0
                title: msg.title
                status: msg.status
                maxWidth: msg.colW
            }
        }
    }
    Component {
        id: artifactC
        Rectangle {
            objectName: "artifactCard"
            // (a deleted artifact's card stays as the record of it: nothing to open, no hover)
            readonly property bool gone: msg.status === "deleted"
            implicitHeight: 54
            radius: Ui.radius
            opacity: gone ? 0.55 : 1
            color: arHover.hovered && !gone ? Ui.raised : Ui.surface
            border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, arHover.hovered && !gone ? 0.6 : 0.3)
            Behavior on color { ColorAnimation { duration: Ui.fast } }
            Behavior on border.color { ColorAnimation { duration: Ui.fast } }
            RowLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 12
                Rectangle {
                    implicitWidth: 30; implicitHeight: 30
                    radius: Ui.smallRadius
                    color: Ui.accentSoft
                    Icon { anchors.centerIn: parent; name: Ui.artifactIcon(msg.meta.kind); size: 16; color: Ui.accent }
                }
                Column {
                    Layout.fillWidth: true
                    spacing: 2
                    Text { textFormat: Text.PlainText; text: msg.title; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold; elide: Text.ElideRight; width: parent.width }
                    Text {
                        textFormat: Text.PlainText
                        text: qsTr("%1 · version %2 · %3").arg(msg.meta.kind === "video" ? qsTr("Video") : msg.meta.kind).arg(msg.meta.version).arg(msg.status === "deleted" ? qsTr("deleted") : msg.status === "created" ? qsTr("new") : qsTr("updated"))
                        color: Ui.muted; font.pixelSize: Ui.fontSmall
                    }
                }
                Row {
                    objectName: "artifactCardOpen"
                    visible: !gone
                    spacing: 2
                    Text { anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText; text: qsTr("Open"); color: Ui.accent; font.pixelSize: Ui.fontSmall }
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: "chevron-right"; size: 14; color: Ui.accent }
                }
            }
            HoverHandler { id: arHover; cursorShape: gone ? Qt.ArrowCursor : Qt.PointingHandCursor }
            TapHandler { enabled: !gone; onTapped: backend.openArtifact(msg.meta.id, 0, false, true) }
        }
    }

    // ---- question for the user ----
    Component {
        id: questionC
        Column {
            id: qrow
            spacing: 4
            // what the agent said after asking, as its turn ended (a short line,
            // ChatModel::settleTurn): dim, under the card, selectable and copyable
            readonly property string saidAfter: msg.meta.said_after || ""
            Rectangle {
                id: qbox
                readonly property bool pending: msg.status === "pending" && backend.inbox.some(i => i.id === msg.meta.id)
                width: parent.width
                height: qcol.implicitHeight + 26
                radius: Math.max(Ui.radius, 12)
                color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, pending ? 0.07 : 0.03)
                border.color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, pending ? 0.45 : 0.18)
                Behavior on color { ColorAnimation { duration: Ui.normal } }
                ColumnLayout {
                    id: qcol
                    x: 16; y: 13
                    width: parent.width - 32
                    spacing: 8
                    Text { textFormat: Text.PlainText; text: qsTr("The agent asks"); color: Ui.warn; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.DemiBold }
                    AskCard {
                        Layout.fillWidth: true
                        itemId: msg.meta.id || ""
                        question: msg.text
                        ask: msg.meta.ask || ({ kind: "text", options: [], allow_other: true })
                        pending: qbox.pending
                        answer: msg.meta.answer || ""
                    }
                }
            }
            SaidAfterLine { width: parent.width; said: qrow.saidAfter }
        }
    }

    // ---- approval: a connected tool's call that asks (McpApprovalCard.qml) ----
    Component {
        id: mcpApprovalC
        McpApprovalCard {
            meta: msg.meta
            pending: msg.status === "pending" && backend.inbox.some(i => i.id === msg.meta.id)
            status: msg.status
        }
    }

    // ---- approval: the agent wants to save a skill (SkillApproval.qml) ----
    Component {
        id: skillApprovalC
        SkillApproval {
            meta: msg.meta
            pending: msg.status === "pending" && backend.inbox.some(i => i.id === msg.meta.id)
            status: msg.status
        }
    }

    // ---- approval: the agent proposes a bootstrap script (BootstrapApproval.qml) ----
    Component {
        id: bootstrapApprovalC
        BootstrapApproval {
            meta: msg.meta
            pending: msg.status === "pending" && backend.inbox.some(i => i.id === msg.meta.id)
            status: msg.status
        }
    }

    // ---- automations: an agent's proposal (AutomationCard.qml), a run, a pause or delete ----
    Component {
        id: automationApprovalC
        AutomationCard {
            meta: msg.meta
            pending: msg.status === "pending" && backend.inbox.some(i => i.id === msg.meta.id)
            status: msg.status
        }
    }
    Component {
        id: automationC
        AutomationEvent {
            kind: msg.status
            name: msg.title
            reason: msg.detail
            meta: msg.meta
            maxWidth: msg.colW
            onOpenThread: (id) => msg.openThread(id)
        }
    }

    // ---- Operator: a change it proposes (Approve / Deny) ----
    Component {
        id: opProposalC
        OperatorChangeCard { proposal: msg.meta }
    }

    // ---- Operator: its health check, one line per area (server data, no model text) ----
    Component {
        id: opHealthC
        Rectangle {
            id: health
            objectName: "operatorHealth"
            readonly property var names: ({ server: qsTr("Server"), machines: qsTr("Machines"), models: qsTr("Models"),
                                            agents: qsTr("Agents"), automations: qsTr("Automations"), backups: qsTr("Backups") })
            implicitHeight: hcol.implicitHeight + 24
            radius: Math.max(Ui.radius, 12)
            color: Ui.surface
            border.color: Ui.line
            ColumnLayout {
                id: hcol
                x: 16; y: 12
                width: parent.width - 32
                spacing: 7
                RowLayout {
                    spacing: 8
                    Icon { name: "activity"; size: 16; color: Ui.accent }
                    Text { textFormat: Text.PlainText; text: qsTr("Health check"); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                    Text {
                        visible: (msg.meta.took_ms || 0) > 0
                        textFormat: Text.PlainText
                        text: qsTr("took %1 s").arg(((msg.meta.took_ms || 0) / 1000).toFixed(1))
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                    }
                }
                Repeater {
                    model: msg.meta.areas || []
                    delegate: RowLayout {
                        id: area
                        required property var modelData
                        objectName: "healthArea"
                        readonly property string level: modelData.level || "ok"
                        readonly property string name: health.names[modelData.area] || modelData.area || ""
                        Layout.fillWidth: true
                        spacing: 8
                        Rectangle { // ok green, warn amber, bad red
                            Layout.alignment: Qt.AlignTop
                            Layout.topMargin: 5
                            width: 8; height: 8; radius: 4
                            color: area.level === "bad" ? Ui.bad : area.level === "warn" ? Ui.warn : Ui.ok
                        }
                        Text {
                            Layout.alignment: Qt.AlignTop
                            Layout.preferredWidth: 96
                            textFormat: Text.PlainText
                            text: area.name
                            color: Ui.strong
                            font.pixelSize: Ui.fontSmall + 1
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            text: area.modelData.text || ""
                            color: Ui.text
                            font.pixelSize: Ui.fontSmall + 1
                        }
                        Text {
                            objectName: "lookIntoIt"
                            Layout.alignment: Qt.AlignTop
                            textFormat: Text.PlainText
                            text: qsTr("look into it")
                            color: area.level === "ok" ? Ui.muted : Ui.accent
                            font.pixelSize: Ui.fontSmall
                            font.underline: lookHover.hovered
                            function go() { msg.ask(qsTr("Look into %1: %2").arg(area.modelData.area || "").arg(area.modelData.text || "")) }
                            activeFocusOnTab: true
                            Keys.onReturnPressed: go()
                            Keys.onSpacePressed: go()
                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("Look into %1").arg(area.name)
                            Accessible.onPressAction: go()
                            HoverHandler { id: lookHover; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: parent.go() }
                        }
                    }
                }
            }
        }
    }

    // ---- Operator: it posted to the Dashboard's feed (Undo takes the post off) ----
    Component {
        id: opPostC
        Item {
            id: post
            objectName: "operatorPost"
            readonly property bool undone: (backend.operatorUndone.indexOf(msg.meta.item_id || "") >= 0)
            // when it is due, as the Dashboard says a day: "today 17:00", "tomorrow 09:00",
            // "3 Jan 09:00" (Unix ms; anything else as the server wrote it)
            readonly property string due: {
                const d = msg.meta.due
                if (!d)
                    return ""
                if (typeof d !== "number")
                    return String(d)
                const at = new Date(d), day = new Date(d), today = new Date()
                day.setHours(0, 0, 0, 0)
                today.setHours(0, 0, 0, 0)
                const days = Math.round((day.getTime() - today.getTime()) / 86400000)
                const name = days === 0 ? qsTr("today") : days === 1 ? qsTr("tomorrow") : at.toLocaleDateString(Qt.locale(), "d MMM")
                return name + " " + at.toLocaleTimeString(Qt.locale(), "HH:mm")
            }
            implicitHeight: prow.implicitHeight + 4
            RowLayout {
                id: prow
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(implicitWidth, parent.width)
                spacing: 8
                Icon { name: "layout-dashboard"; size: 13; color: post.undone ? Ui.muted : Ui.accent; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
                Text {
                    Layout.maximumWidth: msg.colW - 120
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    // (the title's own "%1" is no placeholder: the due time goes in first)
                    text: (post.due !== "" ? qsTr("Posted to the Dashboard: %2 · due %1").arg(post.due).arg(msg.title)
                                           : qsTr("Posted to the Dashboard: %1").arg(msg.title))
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                    font.strikeout: post.undone
                }
                Text {
                    objectName: "operatorUndo"
                    textFormat: Text.PlainText
                    text: post.undone ? qsTr("Undone") : qsTr("Undo")
                    color: post.undone ? Ui.muted : Ui.accent
                    font.pixelSize: Ui.fontSmall
                    font.weight: Font.Medium
                    font.underline: undoHover.hovered && !post.undone
                    function go() { if (!post.undone) backend.undoOperatorPost(msg.meta.item_id || "") }
                    activeFocusOnTab: !post.undone
                    Keys.onReturnPressed: go()
                    Keys.onSpacePressed: go()
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Undo the post")
                    Accessible.onPressAction: go()
                    HoverHandler { id: undoHover; cursorShape: post.undone ? Qt.ArrowCursor : Qt.PointingHandCursor }
                    TapHandler { onTapped: parent.go() }
                }
            }
        }
    }

    // ---- approval: the agent wants to push or open a PR without the user's go-ahead ----
    Component {
        id: approvalC
        Rectangle {
            readonly property bool pending: msg.status === "pending" && backend.inbox.some(i => i.id === msg.meta.id)
            readonly property bool isPR: msg.meta.action === "open_pull_request"
            readonly property bool isTool: msg.meta.action === "tool" // ask mode: a command or edit
            implicitHeight: acol2.implicitHeight + 26
            radius: Math.max(Ui.radius, 12)
            color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, pending ? 0.09 : 0.04)
            border.color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, pending ? 0.5 : 0.2)
            Behavior on color { ColorAnimation { duration: Ui.normal } }
            ColumnLayout {
                id: acol2
                x: 16; y: 13
                width: parent.width - 32
                spacing: 8
                RowLayout {
                    spacing: 8
                    Icon { name: isTool ? Ui.toolIcon(msg.meta.kind === "edit" ? "edit" : "execute") : isPR ? "git-pull-request" : "cloud-upload"; size: 16; color: Ui.warn }
                    Text {
                        textFormat: Text.PlainText
                        text: isTool ? (msg.meta.kind === "edit" ? qsTr("The agent wants to edit a file") : msg.meta.kind === "execute" ? qsTr("The agent wants to run a command") : qsTr("The agent wants to use a tool"))
                            : isPR ? qsTr("The agent wants to open a pull request") : qsTr("The agent wants to push")
                        color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                    }
                }
                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Ui.text
                    font.pixelSize: Ui.fontSmall + 1
                    textFormat: Text.PlainText // agent-written
                    font.family: isTool ? Ui.mono : Qt.application.font.family
                    text: isTool ? (msg.meta.detail || msg.meta.title || "")
                        : isPR ? qsTr("“%1” from %2 in %3").arg(msg.meta.title || "").arg(msg.meta.chat_branch || "").arg(msg.meta.repo || "")
                               : qsTr("Branch %1 of %2 to its remote%3").arg(msg.meta.chat_branch || "").arg(msg.meta.repo || "")
                                     .arg(msg.meta.branch ? qsTr(" as %1").arg(msg.meta.branch) : "")
                }
                Text {
                    textFormat: Text.PlainText
                    visible: !!msg.meta.commit
                    text: qsTr("Commit %1 — exactly this commit is published if you approve").arg((msg.meta.commit || "").slice(0, 12))
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                    font.family: Ui.mono
                }
                StagedDiff { // what approving publishes, from the server's staged copy (only while it waits)
                    objectName: "cardStagedDiff"
                    Layout.fillWidth: true
                    visible: pending && !isTool && !!msg.meta.commit
                    itemId: visible ? msg.meta.id : ""
                    commit: msg.meta.commit || ""
                }
                RowLayout {
                    visible: pending
                    spacing: 8
                    PrimaryButton { text: isTool ? qsTr("Allow") : qsTr("Approve"); onClicked: backend.answer(msg.meta.id, "approve") }
                    PrimaryButton { text: qsTr("Deny"); quiet: true; onClicked: backend.answer(msg.meta.id, "deny") }
                    Text {
                        textFormat: Text.PlainText
                        visible: !isTool
                        text: qsTr("Tip: tick “Allow push / open PR/MR” in the composer when you ask, to skip this.")
                        color: Ui.muted; font.pixelSize: Ui.fontSmall; Layout.leftMargin: 6
                    }
                }
                RowLayout {
                    visible: !pending
                    spacing: 5
                    Icon {
                        visible: msg.status === "approved" || msg.status === "declined"
                        name: msg.status === "approved" ? "check" : "x"
                        size: 14
                        color: msg.status === "approved" ? Ui.ok : Ui.muted
                    }
                    Text {
                        textFormat: Text.PlainText
                        // (outcome "done": the chat was marked done before anyone answered: nothing goes out)
                        text: msg.status === "approved" ? (isTool ? qsTr("Allowed") : qsTr("Approved"))
                            : msg.status === "declined" ? ((msg.meta || {}).outcome === "done" ? qsTr("Dropped: the chat was marked done") : qsTr("Denied"))
                            : qsTr("Answered")
                        color: msg.status === "approved" ? Ui.ok : Ui.muted
                        font.pixelSize: Ui.fontSmall + 1
                    }
                }
            }
        }
    }

    // ---- pushed branch / opened PR: a request's card shows how it stands (pr_status) ----
    Component {
        id: gitC
        Rectangle {
            id: gitCard
            objectName: "gitCard"
            readonly property bool isPR: !!msg.meta.number
            readonly property var look: Ui.prLook(msg.meta.state || "open", !!msg.meta.draft)
            readonly property color tint: isPR ? look.tint : Ui.ok
            readonly property string from: msg.meta.from || "" // in the coordinator's chat: the helper's
            implicitHeight: gcol.implicitHeight + 24
            radius: Math.max(Ui.radius, 12)
            color: gHover.hovered ? Ui.raised : Ui.surface
            border.color: Qt.rgba(tint.r, tint.g, tint.b, gHover.hovered ? 0.6 : 0.35)
            Behavior on color { ColorAnimation { duration: Ui.fast } }
            Behavior on border.color { ColorAnimation { duration: Ui.normal } }
            RowLayout {
                id: gcol
                x: 12; y: 12
                width: parent.width - 24
                spacing: 12
                Rectangle {
                    Layout.alignment: Qt.AlignTop
                    implicitWidth: 32; implicitHeight: 32; radius: 9
                    color: Qt.rgba(gitCard.tint.r, gitCard.tint.g, gitCard.tint.b, 0.15)
                    Behavior on color { ColorAnimation { duration: Ui.normal } }
                    Icon { anchors.centerIn: parent; name: gitCard.isPR ? gitCard.look.icon : "cloud-upload"; size: 18; color: gitCard.tint }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Item { // the title, then who opened it (in the coordinator's chat)
                        Layout.fillWidth: true
                        implicitHeight: gTitle.implicitHeight
                        Text {
                            id: gTitle
                            width: Math.min(implicitWidth, parent.width - (gBy.visible ? Math.min(gBy.implicitWidth, parent.width / 2) + 6 : 0))
                            text: msg.title; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold; elide: Text.ElideRight; textFormat: Text.PlainText
                        }
                        Text {
                            id: gBy
                            objectName: "gitCardBy"
                            visible: gitCard.from !== ""
                            x: gTitle.width + 6
                            width: Math.min(implicitWidth, parent.width - x)
                            anchors.baseline: gTitle.baseline
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            text: qsTr("by %1").arg((backend.threads, backend.chatTitle(gitCard.from)) || qsTr("an agent"))
                            color: byHover.hovered ? Ui.link : Ui.muted
                            font.pixelSize: Ui.fontSmall + 1
                            HoverHandler { id: byHover; cursorShape: Qt.PointingHandCursor }
                            TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: msg.openThread(gitCard.from) }
                            Accessible.role: Accessible.Link
                            Accessible.name: text
                            Accessible.onPressAction: msg.openThread(gitCard.from)
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        text: (gitCard.isPR && msg.meta.repo ? msg.meta.repo + "  ·  " : "") + (msg.text || (msg.meta.url || ""))
                        textFormat: Text.PlainText
                        color: Ui.muted; font.pixelSize: Ui.fontSmall; elide: Text.ElideRight
                    }
                    PrStatusChips {
                        objectName: "gitCardStatus"
                        visible: gitCard.isPR
                        Layout.fillWidth: true
                        Layout.topMargin: 5
                        pr: msg.meta
                    }
                }
                Row {
                    Layout.alignment: Qt.AlignTop
                    visible: !!msg.meta.url
                    spacing: 6
                    CopyButton { // the request's (or branch's) address, exactly
                        id: copyLink
                        objectName: "gitCardCopyLink"
                        anchors.verticalCenter: parent.verticalCenter
                        text: msg.meta.url || ""
                        labelled: true
                        word: qsTr("Copy link")
                        icon: "link"
                        tint: Ui.link
                    }
                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 4
                        Text { anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText; text: qsTr("Open"); color: Ui.link; font.pixelSize: Ui.fontSmall + 1 }
                        Icon { anchors.verticalCenter: parent.verticalCenter; name: "external-link"; size: 14; color: Ui.link }
                    }
                }
            }
            HoverHandler { id: gHover; cursorShape: msg.meta.url ? Qt.PointingHandCursor : Qt.ArrowCursor }
            // A tap on Copy link or on "by <agent>" is theirs, not the card's: told by where the
            // tap landed, not by hover, so a touch or a pen (which hover nothing) don't also
            // open the request.
            function onItsOwn(item, at) { return item.visible && item.contains(item.mapFromItem(gitCard, at)) }
            TapHandler {
                onTapped: (point) => {
                    if (msg.meta.url && !gitCard.onItsOwn(copyLink, point.position) && !gitCard.onItsOwn(gBy, point.position))
                        backend.openLink(msg.meta.url)
                }
            }
            Accessible.role: msg.meta.url ? Accessible.Link : Accessible.StaticText
            Accessible.name: msg.title
            Accessible.onPressAction: if (msg.meta.url) backend.openLink(msg.meta.url)
        }
    }

    // ---- error ----
    Component {
        id: errorC
        Rectangle {
            implicitHeight: et.implicitHeight + 16
            radius: Ui.smallRadius
            color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.08)
            border.color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.35)
            Text {
                textFormat: Text.PlainText
                id: et
                x: 12; y: 8
                width: parent.width - 24
                text: msg.text
                color: Ui.bad
                font.pixelSize: Ui.fontSmall + 1
                wrapMode: Text.Wrap
            }
        }
    }
}
