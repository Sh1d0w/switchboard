import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Switchboard

// The message box under a transcript (ChatPane's, OperatorPage's): the text, the keys it takes,
// and Send (Stop while the other side works). A project's chat (extras) also has its files, "/"
// for the project's skills, "@" for models and colours, "#" for its artifacts and the push / PR
// permission chips; Operator's box has none of those. Hex colours get a swatch in both.
// The lists that open above it draw over `overlay` (the pane), which they fill.
//   Composer { overlay: pane; extras: true; working: pane.working; onSubmitted: (text, ...) => … }
Item {
    id: box
    property Item overlay: parent
    property bool extras: true      // a project's chat: files, skills, @models, #artifacts, permissions
    property bool working: false    // the other side works: Enter queues the message
    property bool canSendNow: true  // while working, Ctrl+Enter sends now (its current step stops)
    property bool closed: false     // read only (an ended consult agent): nothing is sent
    property bool coordinator: false // (the model list: a coordinator's mentions start agents)
    property bool modelChip: false  // the chat's model and effort beside the attach button (ModelChip.qml)
    signal pickModel()
    property string chatId: ""      // the chat the files are kept for (each keeps its own)
    property string placeholder: ""
    property string inputName: "composerInput"
    // a chip at the box's left saying where the message goes ("" none): Operator's scope
    property string scopeIcon: ""
    property string scopeText: ""

    property alias input: field
    property alias tokens: mentionTokens // the @model tokens and #artifact links in the text
    property alias strip: fileStrip // the files for the next message
    property alias colorPicker: colorPopup
    readonly property var skillPicker: skillLoader.item
    readonly property var mentionPicker: mentionLoader.item
    readonly property var artifactPicker: artifactLoader.item
    readonly property var workflowPicker: workflowLoader.item
    readonly property bool skillListOpen: !!skillPicker && skillPicker.shown
    readonly property bool mentionListOpen: !!mentionPicker && mentionPicker.shown
    readonly property bool artifactListOpen: !!artifactPicker && artifactPicker.shown
    readonly property bool workflowListOpen: !!workflowPicker && workflowPicker.shown
    readonly property bool listOpen: skillListOpen || mentionListOpen || artifactListOpen || workflowListOpen // Esc closes it, nothing else

    // the message, as it is to be sent: its text, the permissions given with it, its files, its
    // @model tokens, and whether it goes now (Ctrl+Enter while working)
    signal submitted(string text, bool push, bool pr, var attachments, var mentions, bool now)
    signal stopRequested()
    signal openImage(var items, int index)

    // Permission carried by the message itself. When the text mentions pushing or a PR/MR,
    // the box offers the permission as chips; it is only given when the user clicks them
    // (words alone never grant anything: "don't push yet" mentions push too).
    readonly property bool mentionsGit: extras && (/\b(push|publish|pull request|merge request)\b/i.test(field.text) || /\b(PR|MR)s?\b/.test(field.text))
    property bool grantPush: false
    property bool grantPR: false
    function resetGrants() { grantPush = false; grantPR = false }
    // a token whose model is gone: the message can't go until it's replaced
    readonly property bool goneMention: backend.modelsLoaded && mentionTokens.mentions.some(m => !backend.models.some(x => x.id === m.model_id))

    // Enter while files still upload sends once they're done.
    property bool sendQueued: false
    property bool sendNow: false // (what Enter asked for, kept while files upload)
    function send(now) {
        if (box.closed) // (read only: nothing takes a message)
            return
        if (now !== undefined)
            sendNow = !!now
        const text = field.text.trim()
        if (text === "" && fileStrip.count === 0) {
            sendQueued = false
            return
        }
        if (skillPicker && skillPicker.takeTyped(text)) { // /compact, /clear: an action on the chat, not a message (files stay)
            sendQueued = false
            return
        }
        if (workflowPicker && workflowPicker.takeTyped(text)) { // $workflow task: a run starts, nothing is sent
            sendQueued = false
            return
        }
        if (fileStrip.failed > 0) {
            sendQueued = false
            backend.toast(qsTr("Remove the files that couldn't be attached first"))
            return
        }
        if (fileStrip.uploading > 0) {
            sendQueued = true
            return
        }
        if (goneMention) { // (the note under the text says why)
            sendQueued = false
            return
        }
        sendQueued = false
        const goesNow = sendNow && box.working && box.canSendNow
        sendNow = false
        // The box is emptied before the message goes: one refused at once (nothing is asked of
        // the server) comes back into an empty box, where a box still full would keep what it
        // has and then lose it.
        const push = grantPush, pr = grantPR, files = fileStrip.refs(), mentions = mentionTokens.payload(text)
        field.text = ""
        mentionTokens.clear()
        fileStrip.clear()
        resetGrants()
        box.submitted(text, push, pr, files, mentions, goesNow)
    }
    // files dropped or picked: they attach to the message being written
    function addFiles(urls) {
        if (!box.extras)
            return
        fileStrip.addUrls(urls)
        field.forceActiveFocus()
    }

    implicitHeight: frame.height + 30
    Rectangle {
        id: glow // focus halo behind the card
        anchors.fill: frame
        anchors.margins: -3
        radius: frame.radius + 3
        color: "transparent"
        border.width: 3
        border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.22)
        opacity: field.activeFocus ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Ui.normal } }
    }
    // A real soft shadow, drawn behind the card (no offscreen layer).
    SoftShadow {
        anchors.fill: frame
        radius: frame.radius
        offsetY: 6
        blur: field.activeFocus ? 28 : 18
        color: Qt.rgba(0, 0, 0, field.activeFocus ? 0.5 : 0.35)
        Behavior on blur { NumberAnimation { duration: Ui.normal } }
    }
    Rectangle {
        id: frame
        anchors.horizontalCenter: parent.horizontalCenter
        y: 8
        width: Math.min(800, parent.width - 40)
        height: Math.min(Math.max(field.implicitHeight, 24), 200) + 56 + (fileStrip.count > 0 ? fileStrip.implicitHeight + 6 : 0)
        radius: Math.max(Ui.radius, 16)
        color: Ui.surface
        border.color: field.activeFocus ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.75) : Ui.line
        Behavior on border.color { ColorAnimation { duration: Ui.normal } }
        Behavior on height { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        AttachmentStrip {
            id: fileStrip
            chatId: box.chatId // each chat keeps its own files
            visible: box.extras
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.leftMargin: 14
            anchors.rightMargin: 14
            anchors.topMargin: count > 0 ? 6 : 0
            height: implicitHeight
            opacity: count > 0 ? 1 : 0
            Behavior on height { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
            Behavior on opacity { NumberAnimation { duration: Ui.normal } }
            onOpenImage: (items, index) => box.openImage(items, index)
            onUploadingChanged: if (uploading === 0 && box.sendQueued) box.send()
        }
        ScrollView {
            id: inputScroll
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: fileStrip.bottom
            anchors.bottom: tools.top
            anchors.leftMargin: 16
            anchors.rightMargin: 16
            anchors.topMargin: 8
            TextArea {
                id: field
                objectName: box.inputName
                // Material hides its own placeholder in a background-less field; draw ours.
                Text {
                    textFormat: Text.PlainText
                    visible: field.text === "" && !field.preeditText
                    y: field.topPadding
                    text: box.placeholder
                    color: Ui.muted
                    font: field.font
                }
                color: Ui.strong
                font.pixelSize: Ui.fontBody + 1
                wrapMode: TextEdit.Wrap
                readOnly: box.sendQueued // what goes is what was there when Enter was pressed
                background: null
                selectionColor: Ui.selection
                leftPadding: 0
                rightPadding: 0
                // the @model tokens and the artifact links ("#") in it: where they are, their
                // look, and taking one out whole
                Mentions {
                    id: mentionTokens
                    document: field.textDocument
                    artifactLinks: box.extras
                    linkMuted: Ui.muted
                    known: backend.models.map(m => m.id)
                    checkKnown: backend.modelsLoaded // (not before they're loaded)
                    tint: Ui.accent
                    fill: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.18)
                    goneTint: Ui.bad
                    goneUnderline: Ui.bad // its model is gone: the message won't go until it's replaced (goneMention)
                    swatches: true // hex colours get a swatch after them, drawn below
                    swatchRoom: field.swatchSize + 5 // (2 px before it, 3 after)
                }
                // A hex colour's swatch, in the room after its last digit (Mentions.swatches):
                // a click opens the colour picker on it, to change it in place.
                readonly property int swatchSize: Math.round(font.pixelSize * 0.8)
                property int swatchesMoved: 0
                Connections { target: mentionTokens; function onSwatchesMoved() { field.swatchesMoved++ } }
                Repeater {
                    model: mentionTokens.swatchList
                    Image {
                        id: sw
                        required property var modelData
                        objectName: "composerSwatch"
                        // (where the room ends: after the last digit, on its line)
                        readonly property rect last: (field.swatchesMoved, field.width, field.contentHeight, field.positionToRectangle(modelData.end - 1))
                        readonly property rect after: (field.swatchesMoved, field.width, field.contentHeight, field.positionToRectangle(modelData.end))
                        readonly property real roomEnd: after.y === last.y ? after.x : last.x + field.font.pixelSize * 0.6 + mentionTokens.swatchRoom
                        x: roomEnd - mentionTokens.swatchRoom + 2
                        y: last.y + (last.height - height) / 2
                        width: field.swatchSize
                        height: field.swatchSize
                        source: "image://swatch/" + modelData.color.slice(1) + "/" + String(Qt.rgba(Ui.strong.r, Ui.strong.g, Ui.strong.b, 0.4)).slice(1)
                        sourceSize.width: width
                        sourceSize.height: height
                        scale: swHover.hovered ? 1.15 : 1
                        Behavior on scale { NumberAnimation { duration: Ui.fast } }
                        HoverHandler { id: swHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: box.pickColor(sw.modelData.color, sw.modelData.start, sw.modelData.end, false) }
                        ToolTip.visible: swHover.hovered && !colorPopup.opened
                        ToolTip.delay: 500
                        ToolTip.text: qsTr("%1 · click to change it").arg(sw.modelData.color)
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Color %1, change it").arg(sw.modelData.color)
                        Accessible.onPressAction: box.pickColor(sw.modelData.color, sw.modelData.start, sw.modelData.end, false)
                    }
                }
                Keys.onPressed: (e) => {
                    if (box.skillPicker && box.skillPicker.handleKey(e)) return // "/" opens the project's skills
                    if (box.mentionPicker && box.mentionPicker.handleKey(e)) return // "@" opens the models
                    if (box.artifactPicker && box.artifactPicker.handleKey(e)) return // "#" opens the project's artifacts
                    if (box.workflowPicker && box.workflowPicker.handleKey(e)) return // "$" opens the project's workflows
                    if ((e.key === Qt.Key_Backspace || e.key === Qt.Key_Delete) && !field.readOnly) { // a token goes whole
                        const r = mentionTokens.deleteRange(field.cursorPosition, field.selectionStart, field.selectionEnd, e.key === Qt.Key_Backspace)
                        if (r.start >= 0) {
                            field.remove(r.start, r.end)
                            field.cursorPosition = r.start
                            e.accepted = true
                            return
                        }
                    }
                    if (box.extras && e.matches(StandardKey.Paste) && fileStrip.paste()) { // an image or files: attach them
                        e.accepted = true
                        return
                    }
                    if ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter) && !(e.modifiers & Qt.ShiftModifier)) {
                        // Ctrl+Enter while the agent works: Send now (its current step stops for this)
                        box.send(box.working && (e.modifiers & Qt.ControlModifier))
                        e.accepted = true
                    }
                }
            }
        }
        RowLayout {
            id: tools
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: 14
            anchors.rightMargin: 8
            anchors.bottomMargin: 8
            height: 36
            spacing: 8
            AttachButton { visible: box.extras; onPicked: (urls) => box.addFiles(urls) }
            ModelChip { visible: box.modelChip; Layout.alignment: Qt.AlignVCenter; onClicked: box.pickModel() }
            Chip { // where the message goes (Operator's scope)
                objectName: "composerScope"
                visible: box.scopeText !== ""
                icon: box.scopeIcon
                text: box.scopeText
                tint: Ui.text
                implicitHeight: 24
            }
            Row {
                spacing: 6
                visible: box.mentionsGit || box.grantPush || box.grantPR
                opacity: visible ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                Text { textFormat: Text.PlainText; text: qsTr("Allow:"); color: Ui.muted; font.pixelSize: Ui.fontSmall; anchors.verticalCenter: parent.verticalCenter }
                Repeater {
                    model: [{ k: "push", t: qsTr("push") }, { k: "pr", t: qsTr("open PR/MR") }]
                    delegate: Chip {
                        required property var modelData
                        readonly property bool on: modelData.k === "push" ? box.grantPush : box.grantPR
                        text: modelData.t
                        icon: on ? "check" : ""
                        filled: on
                        tint: on ? Ui.ok : Ui.muted
                        clickable: true
                        implicitHeight: 24
                        onClicked: {
                            if (modelData.k === "push") box.grantPush = !on
                            else { box.grantPR = !on; if (!on) box.grantPush = true } // a PR needs a push
                        }
                    }
                }
            }
            Item { // the keys, or what holds the message back
                Layout.fillWidth: true
                implicitHeight: keys.implicitHeight
                clip: true
                readonly property string note: box.sendQueued ? qsTr("Sends when the upload finishes")
                                             : fileStrip.failed > 0 ? qsTr("Remove the files that couldn't be attached to send")
                                             : box.goneMention ? qsTr("A mentioned model is gone: replace it to send") : ""
                Row {
                    id: keys
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 5
                    visible: parent.note === ""
                    opacity: field.activeFocus ? 0.9 : 0.55
                    Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                    Repeater {
                        model: box.working ? [{ k: qsTr("Enter"), t: qsTr("queue") }].concat(box.canSendNow ? [{ k: qsTr("Ctrl+Enter"), t: qsTr("send now") }] : [])
                                                .concat([{ k: qsTr("Shift+Enter"), t: qsTr("new line") }])
                                           : [{ k: qsTr("Enter"), t: qsTr("send") }, { k: qsTr("Shift+Enter"), t: qsTr("new line") }]
                        delegate: Row {
                            required property var modelData
                            spacing: 4
                            rightPadding: 6
                            KeyCap { text: modelData.k; tint: Ui.muted; pixelSize: Ui.fontSmall - 1 }
                            Text { textFormat: Text.PlainText; anchors.verticalCenter: parent.verticalCenter; text: modelData.t; color: Ui.muted; font.pixelSize: Ui.fontSmall - 1 }
                        }
                    }
                }
                Text {
                    textFormat: Text.PlainText
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width
                    visible: parent.note !== ""
                    text: parent.note
                    elide: Text.ElideRight
                    color: fileStrip.failed > 0 || box.goneMention ? Ui.bad : Ui.muted
                    font.pixelSize: Ui.fontSmall - 1
                }
            }
            SendButton {
                objectName: box.inputName + "Send"
                hasText: (field.text.trim() !== "" || fileStrip.count > 0) && fileStrip.failed === 0 && !box.goneMention
                working: box.working
                queued: box.sendQueued
                onSend: box.send(false)
                onStop: box.stopRequested()
            }
        }
    }

    // The project's skills above the box while a message starts with "/" (SkillPicker.qml).
    Loader {
        id: skillLoader
        parent: box.overlay
        anchors.fill: parent
        z: 10
        active: box.extras
        sourceComponent: Component {
            SkillPicker {
                objectName: "skillPicker"
                input: field
                card: frame
                locked: box.sendQueued
            }
        }
    }

    // The models above the box while an @mention is typed (MentionPicker.qml).
    Loader {
        id: mentionLoader
        parent: box.overlay
        anchors.fill: parent
        z: 10
        active: box.extras
        sourceComponent: Component {
            MentionPicker {
                input: field
                card: frame
                tracker: mentionTokens
                coordinator: box.coordinator
                locked: box.sendQueued
                rivalAt: box.artifactPicker && box.artifactPicker.contends ? box.artifactPicker.at : -1
                colors: true // "@color": the colour picker
                onColorChosen: (at, end) => box.pickColor("", at, end, true)
            }
        }
    }

    // The project's artifacts above the box while a "#" reference is typed (ArtifactPicker.qml).
    Loader {
        id: artifactLoader
        parent: box.overlay
        anchors.fill: parent
        z: 10
        active: box.extras
        sourceComponent: Component {
            ArtifactPicker {
                input: field
                card: frame
                tracker: mentionTokens
                locked: box.sendQueued
                rivalAt: box.mentionPicker && box.mentionPicker.live ? box.mentionPicker.at : -1
            }
        }
    }

    Loader {
        id: workflowLoader
        parent: box.overlay
        anchors.fill: parent
        z: 10
        active: box.extras && backend.workflowsSupported
        sourceComponent: Component { WorkflowPicker { input: field; card: frame; locked: box.sendQueued } }
    }

    // A colour for the message, as its hex: for "@color" (replacing it), or for a colour's swatch
    // in the text (changing it). Over the caret; the text is changed only when one is picked.
    ColorPicker {
        id: colorPopup
        parent: box.overlay
        property int from: -1
        property int to: -1
        property string was: "" // the text it replaces, as it was: a text changed meanwhile isn't touched
        property bool spaced: false // a space after it ("@color": the message goes on)
        onPicked: (color) => {
            if (field.text.slice(from, to) === was && !field.readOnly) {
                field.remove(from, to)
                const space = spaced && field.text.charAt(from) !== " " ? " " : ""
                field.insert(from, color + space)
                field.cursorPosition = from + color.length + (spaced ? 1 : 0)
            }
            field.forceActiveFocus()
        }
        onCanceled: field.forceActiveFocus()
    }
    // Opens the colour picker on color ("" the last one picked) for the text from..to (the caret's
    // line: where it shows).
    function pickColor(color, from, to, spaced) {
        if (field.readOnly)
            return
        colorPopup.from = from
        colorPopup.to = to
        colorPopup.was = field.text.slice(from, to)
        colorPopup.spaced = spaced
        colorPopup.action = spaced ? qsTr("Insert") : qsTr("Change")
        const r = field.positionToRectangle(from)
        const p = field.mapToItem(box.overlay, r.x, r.y)
        colorPopup.x = Math.max(8, Math.min(box.overlay.width - colorPopup.width - 8, p.x - 24))
        colorPopup.y = p.y - colorPopup.implicitHeight - 10 >= 8 ? p.y - colorPopup.implicitHeight - 10 : p.y + r.height + 10
        colorPopup.openWith(color)
    }
}
