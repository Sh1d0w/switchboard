import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// @model mentions for the composer: typing "@" (at the start, after a space or an opening
// bracket or quote; not in an address or in code) opens the models, grouped by account and
// filtered as you type (spaces too: "@opus work"). Arrows choose, Tab or Enter puts the token
// in, Esc closes it for that @. A model that can't run an agent is shown dimmed, with why.
// In the coordinator a mention starts an agent on that model; in any other chat it asks that
// model as a consult agent (core/consult.go). The tokens themselves (their places, look and atomic delete) are the
// composer's Mentions.
// With colors on (the chat composer), a "Color" row leads the list for "@" alone and for a
// query that starts "color" or "colour" ("@c", "@co" too): choosing it gives colorChosen, and
// the composer opens its colour picker (ColorPicker.qml) for the "@color" typed. It is the
// highlighted row from "@col" on, or when no model matches; before that the first model is, so
// Enter after "@", "@c" or "@co" still takes a model (claude…, codestral…).
//   MentionPicker { input: input; card: card; tracker: tokens }
// (A design canvas's comment pop-up has it too, CanvasComposer: its chat, and the list under the
// card when the card is near the canvas's top.)
Item {
    id: mp
    required property Item input     // the composer's TextArea
    required property Item card      // the composer's card, which the list sits above
    required property QtObject tracker // the composer's Mentions
    property bool coordinator: false // the chat is a coordinator: mentions start agents
    property bool locked: false      // a send is waiting (for uploads): the message is fixed until it goes
    property int rivalAt: -1         // where a "#" artifact reference being typed starts (ArtifactPicker): the one nearer the cursor wins
    property bool below: false       // the list goes under the card, not above it
    property bool colors: false      // a "Color" row: choosing it gives colorChosen instead of putting a token in
    signal colorChosen(int at, int end) // the Color row was chosen for the @ at `at`, typed up to `end` (the cursor)
    z: 10
    // where the card is, in this item (which fills the chat pane); recomputed on resizes
    readonly property point cardAt: (width, height, card.width, card.height, card.parent.y, card.x, card.y, card.mapToItem(mp, 0, 0))
    // the room the list has, beside the card on its side
    readonly property real room: below ? height - (cardAt.y + card.height) - 10 : cardAt.y - 10

    // the @ being typed after: re-read once the text, the cursor and the tokens have settled
    // (typing changes the text before it moves the cursor: never from the half-way state)
    property var q: ({ at: -1, query: "" })
    function reread() { q = tracker.query(input.text, input.cursorPosition) }
    Connections {
        target: mp.input
        function onTextChanged() { Qt.callLater(mp.reread) }
        function onCursorPositionChanged() { Qt.callLater(mp.reread) }
    }
    Connections { target: mp.tracker; function onMentionsChanged() { Qt.callLater(mp.reread) } }
    readonly property int at: q.at
    readonly property string query: q.query || ""
    property int dismissedAt: -1 // the @ Esc closed the list for
    // the @ typed in this editing session: only that one opens the list (not an "@word" a draft,
    // a restored message or an undo brings back)
    property int armedAt: -1
    function reset() { armedAt = -1; dismissedAt = -1 }
    readonly property var modelRows: at >= 0 ? tracker.rows(backend.models, backend.providers, query, 50) : []
    // "@", or a query on the way to "color"/"colour": the Color row first
    readonly property bool colorRow: colors && at >= 0 && (q => q === "" || "color".startsWith(q) || "colour".startsWith(q))(query.trim().toLowerCase())
    readonly property var rows: colorRow ? [{ id: "@color", kind: "color", provider_id: "", label: qsTr("Color"), name: "", usable: true, reason: "" }].concat(modelRows)
                                         : modelRows
    readonly property bool hasUsable: rows.some(r => r.usable)
    readonly property bool live: at >= 0 && at === armedAt && dismissedAt !== at
    readonly property bool shown: live && !(rivalAt > at) && input.activeFocus && !locked && input.preeditText === ""
                                  && (rows.length > 0 || !/\s/.test(query)) // (nothing matching words with spaces: just text)
    property string current: backend.thread.model_id || "" // the chat's model ("this chat")

    // the next row that can be chosen from i on, going step (-1 when none can)
    function usableFrom(i, step) {
        const n = rows.length
        for (let k = 0; k < n; k++) {
            const j = ((i + step * k) % n + n) % n
            if (rows[j].usable) return j
        }
        return -1
    }
    // the highlighted row, by model: kept when the rows change for other reasons (the models
    // reloaded); the first one again when the query changes (the first model, not the Color row
    // before it, until the query is "col…")
    property string selectedId: ""
    property string rowsQuery: ""
    function firstRow() { return colorRow && query.trim().length < 3 && modelRows.some(r => r.usable) ? usableFrom(1, 1) : usableFrom(0, 1) }
    // (set once the list has its new rows: a new model puts its current row back to the first)
    property int placeAt: -1
    function place() { if (placeAt >= 0 && placeAt < list.count) list.currentIndex = placeAt; placeAt = -1 }
    onShownChanged: if (shown) { placeAt = firstRow(); Qt.callLater(place) }
    onRowsChanged: {
        const keep = query === rowsQuery ? rows.findIndex(r => r.id === selectedId && r.usable) : -1
        rowsQuery = query
        placeAt = keep >= 0 ? keep : firstRow()
        list.currentIndex = placeAt
        Qt.callLater(place)
    }
    onQChanged: {
        // a space typed with nothing matching: it was just an at sign
        // (q's own fields: the properties made from it may not have caught up yet)
        if (q.at >= 0 && /\s$/.test(q.query) && tracker.rows(backend.models, backend.providers, q.query, 1).length === 0) dismissedAt = q.at
    }
    // the @ Esc closed it for is gone: an @ typed there again opens it
    Connections {
        target: mp.input
        function onTextChanged() {
            if (mp.dismissedAt >= 0 && mp.input.text.charAt(mp.dismissedAt) !== "@") mp.dismissedAt = -1
            if (mp.input.text === "") mp.reset() // (sent, or cleared)
        }
    }

    function choose(r) {
        if (locked || !r || !r.usable || at < 0) return
        if (r.kind === "color") { // (the @color stays as typed until a colour is picked)
            dismissedAt = at
            colorChosen(at, input.cursorPosition)
            return
        }
        const a = at, end = input.cursorPosition
        input.remove(a, end)
        const spaced = input.text.charAt(a) === " "
        input.insert(a, r.token + (spaced ? "" : " "))
        tracker.add(r.id, r.token, a)
        input.cursorPosition = a + r.token.length + 1
        input.forceActiveFocus()
    }

    // Called by the composer's key handler: true when the list took the key.
    function handleKey(e) {
        if (e.text === "@" && !locked) armedAt = Math.min(input.selectionStart, input.selectionEnd) // (where it goes)
        // (the list follows the text a moment later: a key that acts on it reads the text as it is now)
        if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter || e.key === Qt.Key_Tab) reread()
        if (!shown) return false
        switch (e.key) {
        case Qt.Key_Up:
        case Qt.Key_Down:
        case Qt.Key_Tab:
            if (!hasUsable) return false // (nothing to choose: the keys work as usual)
            if (e.key === Qt.Key_Tab) choose(rows[list.currentIndex])
            else list.currentIndex = usableFrom(list.currentIndex + (e.key === Qt.Key_Up ? -1 : 1), e.key === Qt.Key_Up ? -1 : 1)
            e.accepted = true
            return true
        case Qt.Key_Return:
        case Qt.Key_Enter:
            if ((e.modifiers & Qt.ShiftModifier) || !hasUsable) return false // (nothing to put in: Enter sends)
            choose(rows[list.currentIndex])
            e.accepted = true
            return true
        case Qt.Key_Escape:
            dismissedAt = at
            e.accepted = true
            return true
        }
        return false
    }

    Item {
        id: panelBox
        objectName: "mentionPanel"
        x: mp.cardAt.x
        width: Math.min(mp.card.width, 520)
        height: panel.height
        y: mp.below ? mp.cardAt.y + mp.card.height + 10 : mp.cardAt.y - height - 10
        opacity: mp.shown ? 1 : 0
        visible: opacity > 0.01
        transform: Translate { y: mp.shown ? 0 : mp.below ? -10 : 10; Behavior on y { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } } }
        Behavior on opacity { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        // (the list's own: a press, the wheel or the mouse over it never reaches what's under it,
        // such as a canvas's page; not while it fades out: a click there is for what's under it)
        MouseArea { anchors.fill: parent; enabled: mp.shown; hoverEnabled: true; acceptedButtons: Qt.AllButtons; cursorShape: Qt.ArrowCursor; onWheel: (w) => w.accepted = true }

        SoftShadow {
            anchors.fill: panel
            radius: panel.radius
            offsetY: 8
            blur: 30
            color: Qt.rgba(0, 0, 0, 0.45)
        }
        Rectangle {
            id: panel
            width: parent.width
            height: foot.y + foot.height
            Behavior on height { NumberAnimation { duration: Ui.fast; easing.type: Easing.OutCubic } }
            radius: Math.max(Ui.radius, 14)
            color: Ui.raised
            border.color: Ui.line
            clip: true

            RowLayout {
                id: head
                x: 14; y: 10
                width: parent.width - 28
                height: 22
                spacing: 6
                Icon { name: "at-sign"; size: 13; color: Ui.accent }
                Text { textFormat: Text.PlainText; text: qsTr("Models"); color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.DemiBold }
                Item { Layout.fillWidth: true }
                KeyCap { text: qsTr("Enter"); tint: Ui.muted; pixelSize: Ui.fontSmall - 1 }
                Text { textFormat: Text.PlainText; text: qsTr("insert"); color: Ui.muted; font.pixelSize: Ui.fontSmall - 1; Layout.rightMargin: 6 }
                KeyCap { text: qsTr("Esc"); tint: Ui.muted; pixelSize: Ui.fontSmall - 1 }
                Text { textFormat: Text.PlainText; text: qsTr("close"); color: Ui.muted; font.pixelSize: Ui.fontSmall - 1 }
            }

            ListView {
                id: list
                objectName: "mentionList"
                onCurrentIndexChanged: mp.selectedId = mp.rows[currentIndex] ? mp.rows[currentIndex].id : ""
                x: 6
                y: head.y + head.height + 4
                width: parent.width - 12
                // (a short window: no taller than the room beside the composer, two rows at least)
                height: mp.rows.length ? Math.min(contentHeight, 360, Math.max(76, mp.room - y - foot.height - 12)) : 0
                clip: true
                model: mp.rows
                boundsBehavior: Flickable.StopAtBounds
                highlightMoveDuration: 140
                highlightMoveVelocity: -1
                highlightFollowsCurrentItem: true
                highlight: Rectangle {
                    radius: Math.max(Ui.smallRadius, 9)
                    color: Ui.selection
                    border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.35)
                }
                ScrollBar.vertical: ScrollBar { policy: list.contentHeight > list.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }
                section.property: "provider_id"
                section.delegate: Item { // the account: its kind's icon and its name
                    id: sect
                    required property string section
                    readonly property var provider: backend.providers.find(p => p.id === sect.section) || ({})
                    width: list.width
                    height: sect.section === "" ? 0 : 28 // (the Color row has no account)
                    visible: height > 0
                    Row {
                        x: 10
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 5
                        spacing: 6
                        Icon { anchors.verticalCenter: parent.verticalCenter; name: Ui.providerIcon(sect.provider.kind); size: 12; color: Ui.muted }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            textFormat: Text.PlainText
                            text: (sect.provider.name || "").toUpperCase()
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall - 1
                            font.letterSpacing: 1.1
                            font.weight: Font.DemiBold
                        }
                    }
                }
                delegate: Item {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property bool current: ListView.isCurrentItem
                    width: list.width
                    height: 38
                    opacity: modelData.usable ? 1 : 0.45
                    readonly property bool isColor: modelData.kind === "color"
                    RowLayout { // the Color row: its icon, and what it does
                        visible: row.isColor
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 12
                        spacing: 6 // (the label lines up with the models')
                        Icon { name: "palette"; size: 14; color: Ui.accent }
                        Text {
                            textFormat: Text.PlainText
                            text: row.modelData.label
                            color: Ui.strong
                            font.pixelSize: Ui.fontBody
                            font.weight: Font.Medium
                        }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: qsTr("pick a color, sent as its hex")
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall
                            elide: Text.ElideRight
                        }
                    }
                    RowLayout {
                        visible: !row.isColor
                        anchors.fill: parent
                        anchors.leftMargin: 28
                        anchors.rightMargin: 12
                        spacing: 8
                        Text {
                            textFormat: Text.PlainText
                            text: row.modelData.label
                            color: Ui.strong
                            font.pixelSize: Ui.fontBody
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                            Layout.maximumWidth: list.width * 0.5
                        }
                        Text {
                            Layout.fillWidth: true
                            visible: row.modelData.name !== row.modelData.label
                            textFormat: Text.PlainText
                            text: row.modelData.name
                            color: Ui.muted
                            font.family: Ui.mono
                            font.pixelSize: Ui.fontSmall
                            elide: Text.ElideRight
                        }
                        Item { Layout.fillWidth: true; visible: row.modelData.name === row.modelData.label }
                        Text { // why it can't be picked
                            visible: !row.modelData.usable
                            textFormat: Text.PlainText
                            text: row.modelData.reason
                            color: Ui.warn
                            font.pixelSize: Ui.fontSmall
                        }
                        Chip { visible: row.modelData.usable && row.modelData.id === mp.current; text: qsTr("this chat"); implicitHeight: 18 }
                    }
                    HoverHandler { cursorShape: row.modelData.usable ? Qt.PointingHandCursor : Qt.ArrowCursor; onHoveredChanged: if (hovered && row.modelData.usable) list.currentIndex = row.index }
                    TapHandler { onTapped: mp.choose(row.modelData) }
                }
            }
            Text {
                id: empty
                // (under the Color row when it's there, unless the query is on its way to "color")
                visible: mp.modelRows.length === 0 && !(mp.colorRow && mp.query.trim() !== "")
                x: 16
                y: list.y + list.height + 4
                width: parent.width - 32
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: backend.models.length === 0 ? qsTr("No models yet. Add a provider in Settings → Models.")
                                                  : qsTr("No model matches “%1”.").arg(mp.query)
                color: Ui.muted
                font.pixelSize: Ui.fontSmall + 1
            }
            Item { // what a mention does here
                id: foot
                x: 0
                y: (empty.visible ? empty.y + empty.implicitHeight : list.y + list.height) + 6
                width: parent.width
                height: footText.implicitHeight + 18
                Rectangle { x: 1; width: parent.width - 2; height: 1; color: Ui.line }
                Text {
                    id: footText
                    x: 14; y: 9
                    width: parent.width - 28
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: mp.coordinator ? qsTr("The coordinator starts an agent on each model you mention, on exactly that account.")
                                         : qsTr("Sending asks the model you mention as a consult agent: it works in this chat's workspace, alongside it, and reports back.")
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                }
            }
        }
    }
}
