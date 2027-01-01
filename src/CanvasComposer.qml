import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes
import Switchboard

// The design canvas's comment pop-up, over the canvas (ArtifactPanel lays it over the page).
// The page only says which part of the design was clicked and where it is on screen (the
// sb-canvas bridge); the text, the send and what was sent are the app's own, so the page can
// never put words in a chat. On a canvas the comment waits with the others (`queueing`: Add, or
// Save for one that waits already; CanvasQueue sends them together); on a document's page it is
// sent at once. compose() and composeAll() write the message.
//
// It sits above the part, with a caret pointing at it (below it when there's no room above),
// and follows it as the canvas pans and zooms; a part out of sight keeps it at the canvas's
// edge, without the caret.
//
// With `models` on (the canvas's comments), "@" in the comment opens the chat composer's model
// picker (MentionPicker: the same trigger rules, accounts, filter and keys) and its tokens are
// the composer's @model tokens (Mentions: atomic, styled, dropped when an edit breaks one, a
// gone model's underlined in red, and then it won't send). The comment still goes to the
// canvas's chat, with the tokens as the message's `mentions`, so the server does what it does for a chat's message: that chat asks the model as a consult agent,
// a coordinator starts an agent on it.
Item {
    id: cc
    objectName: "canvasComposer"
    // the part: a region (A3) or a whole artboard (A), and its name as the page gave it
    property string regionId: ""
    property string label: ""
    readonly property bool whole: /^[A-Z]$/.test(regionId)
    property var history: []        // [{text, version}]: what was sent on this part
    // (while "Sent" shows, the comment just sent stays in the field: the list is what came before)
    readonly property var before: sent ? history.slice(0, -1) : history
    // the last two of them, or all once "N earlier" was clicked (a list that never squeezes the
    // field and Send out: it scrolls past a few lines)
    property bool allHistory: false
    // the comment waits for a send of them all
    property bool queueing: false
    property bool editing: false    // it waits already: Save
    property var waiting: []        // the part's other comments that wait, [{uid, text, locked}]: a click edits one
    signal editRequested(string uid)
    signal anotherRequested()       // (editing: a second comment on the same part)
    readonly property var shownHistory: allHistory ? before : before.slice(-2)
    readonly property int earlier: before.length - shownHistory.length
    property string missing: ""      // the part isn't in the version shown: "A3 isn't in v4…"
    property string toTitle: ""     // the chat it goes to ("" when there's none)
    // (a document's page viewer reuses it: the pin's number on the chip, the words for what was
    // sent, and the part's name for screen readers)
    property string badge: regionId
    property string historyNote: ""
    property string subject: regionId
    // @model mentions (the canvas's comments; a document's comments take none)
    property bool models: false
    property bool coordinator: false // the chat it goes to is a coordinator: a mention starts an agent there
    property string chatModel: ""    // that chat's model ("this chat" in the list)
    // a token whose model is gone: the comment can't go until it's replaced (as the composer's)
    readonly property bool goneMention: backend.modelsLoaded && tokens.mentions.some(m => !backend.models.some(x => x.id === m.model_id))
    readonly property bool mentionListOpen: picker.shown
    // the message's `mentions` for the comment's text: [{model_id, text}], the tokens whole in it
    function payload(text) { return tokens.payload(text) }
    function tokensNow() { return tokens.mentions.map(m => ({ model_id: m.model_id, text: m.text, start: m.start })) }
    // A part's draft into the field, with its tokens. The tokens of the part shown before go
    // first, with what an undo could bring back of them: the same words typed on another part
    // name nobody.
    function load(draft, mentions) {
        resetPicker()
        tokens.clear()
        input.text = draft || ""
        tokens.mentions = mentions || []
    }
    function resetPicker() { picker.reset() } // (a draft's "@word" coming back doesn't open it)
    property bool busy: false
    property string error: ""
    property bool sent: false        // "Sent" for a moment, then it closes
    property var r: null             // the part's box in this item, [x, y, w, h] (null: not known)
    property var area: [0, 0, width, height] // where it may go (the canvas, under its bar)
    // shown (the part stays set while it fades out: it keeps its place, its name and its list)
    property bool open: false
    property alias text: input.text
    readonly property var at: place(r, area, card.width, card.height)
    // where the card is: where `at` says while it's open, the last place while it fades out
    property var spot: ({ x: 0, y: 0, below: false, caret: 0, pointing: false })
    onAtChanged: if (open) spot = at
    onOpenChanged: if (open) spot = at
    signal sendRequested(string text)
    signal cancelRequested()
    signal edited(string text)
    signal sentShown()
    signal mentionsEdited(var list) // the @model tokens changed (picked, broken, deleted, restored)
    signal userActed() // a key or a click in it: the user's own (a page can't make one)

    visible: open || fade.running
    // (the card and the caret take the pointer; the rest of the canvas stays the canvas's)

    // Where the card goes, for the part's box r in the area a, a card w × h: {x, y, below, caret,
    // pointing} (caret: its x in the card). Above the part when it fits, else below it; a part as
    // tall as the area gets it inside its top; out of sight, at the nearest edge, not pointing.
    function place(r, a, w, h) {
        const m = 8, gap = 10
        const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v))
        const ax = a[0], ay = a[1], aw = a[2], ah = a[3]
        const minX = ax + m, maxX = Math.max(ax + m, ax + aw - w - m)
        const minY = ay + m, maxY = Math.max(ay + m, ay + ah - h - m)
        if (!r || r.length !== 4)
            return { x: clamp(ax + (aw - w) / 2, minX, maxX), y: maxY, below: false, caret: w / 2, pointing: false }
        const left = Math.max(r[0], ax), right = Math.min(r[0] + r[2], ax + aw)
        const top = Math.max(r[1], ay), bottom = Math.min(r[1] + r[3], ay + ah)
        const seen = left < right && top < bottom
        const cx = seen ? (left + right) / 2 : clamp(r[0] + r[2] / 2, ax, ax + aw)
        const x = clamp(cx - w / 2, minX, maxX)
        const caret = clamp(cx - x, 16, w - 16)
        if (!seen)
            return { x: x, y: r[1] + r[3] <= ay ? minY : maxY, below: r[1] + r[3] <= ay, caret: caret, pointing: false }
        if (r[1] - gap - h >= minY)
            return { x: x, y: r[1] - gap - h, below: false, caret: caret, pointing: true }
        if (r[1] + r[3] + gap + h <= ay + ah - m)
            return { x: x, y: r[1] + r[3] + gap, below: true, caret: caret, pointing: true }
        return { x: x, y: clamp(top + gap, minY, maxY), below: true, caret: caret, pointing: false }
    }
    // The message for one comment: the artifact and version, the part (its id, and its name on
    // one line without quotes or brackets, at most 80 characters), then the comment as written.
    // (The same text as Android's composeComment; the shared cases: tests/canvas-comments.)
    function compose(title, artifactId, version, id, label, note) {
        return "Feedback on " + linkTo(title, artifactId) + " " + onPart(version, id, label) + ":\n\n" + String(note || "").trim()
    }
    // The message for several, [{id, label, version, text}] in the order they were added: each
    // under its version and part, indented, so no comment's text can pass for another's heading.
    // One is compose()'s.
    function composeAll(title, artifactId, items) {
        if (items.length === 1)
            return compose(title, artifactId, items[0].version, items[0].id, items[0].label, items[0].text)
        return "Feedback on " + linkTo(title, artifactId) + ", " + items.length + " comments to apply together:\n\n"
            + items.map(c => "- " + onPart(c.version, c.id, c.label) + ":\n"
                + String(c.text || "").trim().split(/\r\n|\r|\n/).map(l => l.trim() === "" ? "" : "  " + l).join("\n")).join("\n\n")
    }
    function onPart(version, id, label) {
        const name = String(label || "").replace(/\s+/g, " ").replace(/["\[\]`]/g, "").trim().slice(0, 80)
        return "v" + (version > 0 ? version : 1) + ", " + (/^[A-Z]$/.test(id) ? "artboard " + id : id) + (name !== "" ? " \"" + name + "\"" : "")
    }
    // The title as the server links an artifact (core.ArtifactLink: brackets as parentheses, one
    // line), at most 120 characters; none is the id.
    function linkTo(title, artifactId) {
        let t = String(title || "").replace(/\[/g, "(").replace(/\]/g, ")").replace(/\s+/g, " ").trim()
        if (t.length > 120) { // (as Mentions::linkFor: never half of a character outside the BMP)
            const high = t.charCodeAt(118)
            t = t.slice(0, high >= 0xD800 && high <= 0xDBFF ? 118 : 119).trim() + "…"
        }
        return "[" + (t || artifactId) + "](artifact:" + artifactId + ")"
    }
    // (asked a moment after it opens: closed again meanwhile, the keyboard stays where it is)
    function focusInput() {
        if (!open)
            return
        input.forceActiveFocus()
        input.cursorPosition = input.length
    }
    readonly property bool inputFocused: input.activeFocus
    function trySend() {
        if (busy || sent || (goneMention && !queueing) || (input.text.trim() === "" && !(queueing && editing)))
            return
        cc.sendRequested(input.text)
    }

    SoftShadow {
        x: card.x; y: card.y; width: card.width; height: card.height
        radius: card.radius
        offsetY: 8
        blur: 28
        color: Qt.rgba(0, 0, 0, Ui.light ? 0.18 : 0.5)
        opacity: card.opacity
    }

    Rectangle {
        id: card
        objectName: "canvasComposerCard"
        x: Math.round(cc.spot.x)
        y: Math.round(cc.spot.y)
        width: Math.min(340, Math.max(220, cc.width - 16))
        height: body.implicitHeight + 24
        radius: Ui.cardCorner
        color: Ui.raised
        border.color: input.activeFocus ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.6) : Ui.line
        Behavior on border.color { ColorAnimation { duration: Ui.fast } }
        opacity: cc.open ? 1 : 0
        scale: cc.open ? 1 : 0.96
        transformOrigin: cc.spot.below ? Item.Top : Item.Bottom
        Behavior on opacity { NumberAnimation { id: fade; duration: Ui.fast } }
        Behavior on scale { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        // (a click on the card is the card's, and so is the mouse over it: the canvas under it
        // neither outlines the part there nor shows its comment cursor)
        MouseArea { anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.ArrowCursor; onPressed: { cc.userActed(); input.forceActiveFocus() } }

        ColumnLayout {
            id: body
            x: 12; y: 12
            width: parent.width - 24
            spacing: 8

            RowLayout { // the part: its number and its name
                Layout.fillWidth: true
                spacing: 8
                Rectangle {
                    implicitWidth: idText.implicitWidth + 10
                    implicitHeight: idText.implicitHeight + 4
                    radius: Ui.thumbCorner
                    color: Ui.accentSoft
                    Text {
                        id: idText
                        anchors.centerIn: parent
                        textFormat: Text.PlainText
                        text: cc.badge
                        color: Ui.accentInk
                        font.family: Ui.mono
                        font.pixelSize: Ui.fontSmall
                        font.weight: Font.Bold
                    }
                }
                Text {
                    objectName: "canvasComposerLabel"
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: cc.whole ? qsTr("%1 · whole artboard").arg(cc.label || cc.regionId) : (cc.label || qsTr("Region %1").arg(cc.regionId))
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                IconButton {
                    objectName: "canvasComposerAnother"
                    visible: cc.queueing && cc.editing
                    implicitWidth: 22; implicitHeight: 22
                    icon: "plus"
                    iconSize: 14
                    tint: Ui.muted
                    tip: qsTr("Another comment on %1").arg(cc.subject)
                    onClicked: { cc.userActed(); cc.anotherRequested() }
                }
                IconButton {
                    objectName: "canvasComposerClose"
                    implicitWidth: 22; implicitHeight: 22
                    icon: "x"
                    iconSize: 14
                    tint: Ui.muted
                    tip: qsTr("Close"); keys: "Esc"
                    onClicked: cc.cancelRequested()
                }
            }

            Column { // the part's comments that wait for the send: a click edits one
                objectName: "canvasComposerWaiting"
                Layout.fillWidth: true
                visible: cc.waiting.length > 0
                spacing: 2
                Repeater {
                    model: cc.waiting
                    Rectangle {
                        id: wrow
                        required property var modelData
                        objectName: "canvasComposerWaitingRow"
                        width: parent ? parent.width : 0
                        height: wtext.implicitHeight + 10
                        radius: Ui.rowCorner
                        color: whover.hovered && !modelData.locked ? Ui.lit : "transparent"
                        function edit() { if (!modelData.locked) { cc.userActed(); cc.editRequested(modelData.uid) } }
                        Icon { x: 3; y: 7; name: wrow.modelData.locked ? "loader" : "pencil"; size: 12; color: Ui.muted }
                        Text {
                            id: wtext
                            x: 20; y: 5
                            width: parent.width - 24
                            textFormat: Text.PlainText
                            text: wrow.modelData.text
                            color: Ui.text
                            font.pixelSize: Ui.fontBody
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                        }
                        HoverHandler { id: whover; cursorShape: wrow.modelData.locked ? Qt.ArrowCursor : Qt.PointingHandCursor }
                        TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: wrow.edit() }
                        KeyPress { corner: wrow.radius; onPressed: wrow.edit() }
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Edit: %1").arg(modelData.text)
                        Accessible.onPressAction: wrow.edit()
                    }
                }
            }

            Text { // the ones before the last two, behind a click
                objectName: "canvasComposerEarlier"
                visible: cc.earlier > 0
                textFormat: Text.PlainText
                text: cc.earlier === 1 ? qsTr("1 earlier") : qsTr("%1 earlier").arg(cc.earlier)
                color: earlierHover.hovered ? Ui.strong : Ui.muted
                font.pixelSize: Ui.fontSmall
                font.underline: earlierHover.hovered
                leftPadding: 20
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Show %1 earlier comments").arg(cc.earlier)
                Accessible.onPressAction: cc.allHistory = true
                HoverHandler { id: earlierHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: { cc.userActed(); cc.allHistory = true } }
            }
            Flickable { // what was sent on this part already, oldest first (it scrolls past ~8 lines)
                id: histFlick
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(hist.implicitHeight, 150)
                visible: cc.shownHistory.length > 0
                contentWidth: width
                contentHeight: hist.implicitHeight
                clip: contentHeight > height
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: histFlick.contentHeight > histFlick.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }
                onContentHeightChanged: if (contentHeight > height) contentY = contentHeight - height // (the latest in sight)
                Column {
                    id: hist
                    objectName: "canvasComposerHistory"
                    width: histFlick.width
                    spacing: 6
                    Repeater {
                        model: cc.shownHistory
                        Row {
                            id: hrow
                            required property var modelData
                            width: parent ? parent.width : 0
                            spacing: 8
                            Icon { name: "check"; size: 12; color: Ui.ok; y: 2 }
                            Text {
                                width: hrow.width - 20
                                textFormat: Text.PlainText
                                text: hrow.modelData.text
                                color: Ui.text
                                font.pixelSize: Ui.fontBody
                                wrapMode: Text.Wrap
                                maximumLineCount: 4
                                elide: Text.ElideRight
                                lineHeight: 1.15
                            }
                        }
                    }
                    Text {
                        textFormat: Text.PlainText
                        text: cc.historyNote !== "" ? cc.historyNote : cc.before.length === 1 ? qsTr("Sent on v%1").arg(cc.before[0].version) : qsTr("%1 sent").arg(cc.before.length)
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                        leftPadding: 20
                    }
                }
            }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Ui.line; visible: cc.shownHistory.length > 0 || cc.waiting.length > 0 }
            RowLayout { // the version shown no longer has the part: the comment is still on the one it was picked on
                objectName: "canvasComposerMissing"
                Layout.fillWidth: true
                visible: cc.missing !== ""
                spacing: 6
                Icon { name: "info"; size: 13; color: Ui.muted; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: cc.missing
                    color: Ui.muted
                    font.pixelSize: Ui.fontBody
                    wrapMode: Text.Wrap
                }
            }

            ScrollView { // the comment: grows with what's typed, then scrolls
                id: scroll
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(140, Math.max(36, input.implicitHeight))
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ScrollBar.vertical.policy: contentHeight > availableHeight ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff // (unseen, it would take the clicks at the right edge)
                TextArea {
                    id: input
                    objectName: "canvasComposerInput"
                    placeholderText: cc.before.length || cc.waiting.length ? qsTr("Add a follow-up…") : qsTr("Add a comment…")
                    Accessible.name: qsTr("Comment on %1").arg(cc.subject)
                    KeyNavigation.tab: cc.queueing ? addButton : send
                    placeholderTextColor: Ui.muted
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody
                    wrapMode: TextEdit.Wrap
                    selectionColor: Ui.selection
                    readOnly: cc.busy || cc.sent
                    leftPadding: 2; rightPadding: 2; topPadding: 6; bottomPadding: 6
                    background: null
                    onTextChanged: cc.edited(text)
                    // the @model tokens in it: where they are, their look, and taking one out whole
                    Mentions {
                        id: tokens
                        document: input.textDocument
                        known: backend.models.map(m => m.id)
                        checkKnown: backend.modelsLoaded // (not before they're loaded)
                        tint: Ui.accentInk
                        fill: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.18)
                        goneTint: Ui.bad
                        goneUnderline: Ui.bad // its model is gone: the comment won't go until it's replaced (goneMention)
                        onMentionsChanged: cc.mentionsEdited(mentions)
                    }
                    // Enter sends (or adds); Shift+Enter is a new line; Esc puts the pop-up away (the text stays).
                    // While the models' list is open, its keys first (MentionPicker.handleKey: ↑/↓
                    // choose, Enter or Tab put the token in, Esc closes the list for that @).
                    Keys.onPressed: (e) => {
                        cc.userActed()
                        if (picker.handleKey(e))
                            return
                        if ((e.key === Qt.Key_Backspace || e.key === Qt.Key_Delete) && !input.readOnly) { // a token goes whole
                            const r = tokens.deleteRange(input.cursorPosition, input.selectionStart, input.selectionEnd, e.key === Qt.Key_Backspace)
                            if (r.start >= 0) {
                                input.remove(r.start, r.end)
                                input.cursorPosition = r.start
                                e.accepted = true
                                return
                            }
                        }
                        if ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter) && !(e.modifiers & Qt.ShiftModifier)) {
                            e.accepted = true
                            cc.trySend()
                        } else if (e.key === Qt.Key_Escape) {
                            e.accepted = true
                            cc.cancelRequested()
                        }
                    }
                }
            }

            RowLayout { // the send failed: why, and the way to try again
                objectName: "canvasComposerError"
                Layout.fillWidth: true
                visible: cc.error !== ""
                spacing: 6
                Accessible.role: Accessible.AlertMessage
                Accessible.name: cc.error
                Icon { name: "circle-alert"; size: 13; color: Ui.bad; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: cc.error
                    color: Ui.bad
                    font.pixelSize: Ui.fontBody
                    wrapMode: Text.Wrap
                    maximumLineCount: 3
                    elide: Text.ElideRight
                }
            }

            RowLayout { // who it goes to, and the send
                Layout.fillWidth: true
                spacing: 8
                Icon { name: cc.goneMention ? "circle-alert" : "bot"; size: 13; color: cc.goneMention ? Ui.bad : Ui.muted; visible: cc.goneMention || (!cc.queueing && cc.toTitle !== "") }
                Text {
                    objectName: "canvasComposerTo"
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    // (a gone model's token: why it can't go, in place of "to …", as the composer says it)
                    text: cc.goneMention ? qsTr("A mentioned model is gone: replace it to send") : cc.queueing ? (cc.editing ? qsTr("Editing · not sent yet") : qsTr("Waits until you send")) : cc.toTitle !== "" ? qsTr("to %1").arg(cc.toTitle) : qsTr("No chat to send to")
                    color: cc.goneMention ? Ui.bad : Ui.muted
                    font.pixelSize: Ui.fontBody
                    wrapMode: cc.goneMention ? Text.Wrap : Text.NoWrap
                    elide: Text.ElideRight
                    maximumLineCount: 2
                }
                PrimaryButton { // (Tab from the field: send's place)
                    id: addButton
                    objectName: "canvasComposerAdd"
                    visible: cc.queueing
                    enabled: input.text.trim() !== "" || cc.editing
                    implicitHeight: 30
                    icon: cc.editing ? "check" : "plus"
                    text: cc.editing ? qsTr("Save") : qsTr("Add")
                    KeyNavigation.backtab: input
                    onClicked: { cc.userActed(); cc.trySend() }
                    Tip.shown: pointed && enabled
                    Tip.text: cc.editing ? qsTr("Save") : qsTr("Add to the comments to send"); Tip.keys: "Enter"
                }
                Rectangle { // send: busy while it goes, a check once it's there, Retry after a failure
                    id: send
                    objectName: "canvasComposerSend"
                    visible: !cc.queueing
                    readonly property bool can: cc.toTitle !== "" && !cc.goneMention && input.text.trim() !== "" && !cc.busy && !cc.sent
                    readonly property bool retry: cc.error !== "" && !cc.busy
                    implicitWidth: cc.sent ? sentRow.implicitWidth + 20 : retry ? retryRow.implicitWidth + 20 : 30
                    implicitHeight: 30
                    radius: height / 2
                    color: cc.sent ? Ui.ok : can || cc.busy || retry ? (sendHover.hovered && !cc.busy ? Ui.stepped(Ui.accent, Ui.accentText, 1.08) : Ui.accent) : Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.16)
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                    Behavior on implicitWidth { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                    Accessible.role: Accessible.Button
                    Accessible.name: cc.sent ? qsTr("Sent") : cc.busy ? qsTr("Sending") : retry ? qsTr("Retry") : qsTr("Send")
                    Accessible.onPressAction: cc.trySend()
                    activeFocusOnTab: true
                    KeyNavigation.backtab: input
                    Keys.onPressed: (e) => {
                        cc.userActed()
                        if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter || e.key === Qt.Key_Space) {
                            e.accepted = true
                            cc.trySend()
                        }
                    }
                    border.width: activeFocus ? 2 : 0 // (Tab's ring)
                    border.color: Qt.rgba(Ui.strong.r, Ui.strong.g, Ui.strong.b, 0.7)
                    Icon {
                        anchors.centerIn: parent
                        visible: !cc.busy && !cc.sent && !send.retry
                        name: "arrow-up"
                        size: 16
                        color: send.can ? Ui.accentText : Ui.muted
                    }
                    Spinner { anchors.centerIn: parent; running: cc.busy; visible: cc.busy; size: 14; tint: Ui.accentText }
                    Row {
                        id: retryRow
                        anchors.centerIn: parent
                        visible: send.retry && !cc.sent
                        spacing: 5
                        Icon { name: "rotate-ccw"; size: 13; color: Ui.accentText; anchors.verticalCenter: parent.verticalCenter }
                        Text { textFormat: Text.PlainText; text: qsTr("Retry"); color: Ui.accentText; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
                    }
                    Row {
                        id: sentRow
                        anchors.centerIn: parent
                        visible: cc.sent
                        spacing: 5
                        Icon { name: "check"; size: 14; color: Ui.bg; anchors.verticalCenter: parent.verticalCenter }
                        Text { textFormat: Text.PlainText; text: qsTr("Sent"); color: Ui.bg; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
                    }
                    HoverHandler { id: sendHover; cursorShape: send.can ? Qt.PointingHandCursor : Qt.ArrowCursor }
                    TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: { cc.userActed(); cc.trySend() } }
                    Tip.shown: (sendHover.hovered || send.activeFocus && Ui.showsFocus) && send.can
                    Tip.text: qsTr("Send"); Tip.keys: "Enter"
                }
            }
        }
    }

    // The models, above the card (under it when the card is near the canvas's top) while an
    // @mention is typed: the chat composer's picker (MentionPicker.qml)
    MentionPicker {
        id: picker
        anchors.fill: parent
        input: input
        card: card
        tracker: tokens
        coordinator: cc.coordinator
        current: cc.chatModel
        locked: input.readOnly || !cc.models // (without models it never opens)
        below: card.y - 10 < 220 && cc.height - card.y - card.height > card.y
    }

    Shape { // the caret, pointing at the part (its base covers the card's edge)
        id: caret
        objectName: "canvasComposerCaret"
        visible: cc.spot.pointing && card.opacity > 0
        opacity: card.opacity
        width: 18; height: 9
        x: card.x + Math.round(cc.spot.caret) - width / 2
        y: cc.spot.below ? card.y - height + 1 : card.y + card.height - 1
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: Ui.raised
            strokeColor: card.border.color
            strokeWidth: 1
            startX: 0; startY: cc.spot.below ? caret.height : 0
            PathLine { x: caret.width / 2; y: cc.spot.below ? 0 : caret.height }
            PathLine { x: caret.width; y: cc.spot.below ? caret.height : 0 }
        }
    }

    // "Sent" shows for a moment, then the pop-up goes (not when another part took it over meanwhile)
    Timer { id: sentTimer; interval: 900; onTriggered: cc.sentShown() }
    onSentChanged: sent ? sentTimer.restart() : sentTimer.stop()
    onRegionIdChanged: { sentTimer.stop(); allHistory = false; resetPicker() }
}
