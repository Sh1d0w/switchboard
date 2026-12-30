import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// An agent's question, answered with the control that fits it: one of a few described
// options (a click answers), several of them (tick, then send), yes or no, or free text.
// "Something else" lets the user answer in their own words unless the agent ruled it out.
// Once answered, the choice stays visible. Closed without an answer, the options are plain
// text, and a line says who closed it and why.
ColumnLayout {
    id: card
    property string itemId: ""
    property string question: ""
    property var ask: ({ kind: "text", options: [], allow_other: true })
    property bool pending: true
    property string answer: ""
    property bool closed: false // waits no more, without an answer (neither pending nor closed: not known yet)
    property string closedBy: "" // agent, coordinator, stopped, done, ended; "": an older server, or one that isn't known
    property string closedWhy: ""
    property bool viaOperator: false // Operator's card gave it, approved by the user

    signal linkActivated(string link) // a link in the question was clicked

    readonly property string kind: ask && ask.kind ? ask.kind : "text"
    readonly property var options: ask && ask.options ? ask.options : []
    readonly property bool otherAllowed: kind === "text" || !ask || ask.allow_other !== false
    // A network request (switchboard-core: internal/core/netask.go): the server's card asking
    // the user to let this chat reach one host the project's allowlist refused. The host line
    // is the card's anchor; the question and the fixed options are the server's.
    readonly property var network: ask && ask.network ? ask.network : null
    readonly property var chosen: answer === "" ? [] : answer.split("; ")
    property var picked: [] // multi: labels ticked so far
    property bool writing: kind === "text" // the free answer field is open
    readonly property string sending: backend.answering[itemId] || "" // the answer on its way (one per question)
    readonly property bool sent: sending !== ""
    readonly property bool open: pending && !sent
    readonly property bool asking: !closed && answer === "" // drawn with its controls, which take clicks only while open

    function write() { // the answer in one's own words, or the first option where that's ruled out
        if (otherAllowed) { writing = true; free.forceActiveFocus() }
        else nextItemInFocusChain().forceActiveFocus()
    }
    function send(text) {
        if (!open || text.trim() === "") return
        backend.answer(itemId, text.trim())
    }
    function sendOwn(text) { // in the user's own words (with what's ticked, for several)
        send(kind === "multi" ? picked.concat([text.trim()]).join("\n") : text)
    }
    function toggle(label) {
        const p = picked.slice()
        const i = p.indexOf(label)
        if (i >= 0) p.splice(i, 1); else p.push(label)
        picked = p
    }
    // what was picked or typed survives the card being rebuilt (lists reload)
    function saveDraft() { if (itemId) backend.setAskDraft(itemId, { picked: picked, writing: writing, text: free.text }) }
    Component.onCompleted: {
        const d = itemId ? backend.askDraft(itemId) : {}
        if (d.picked) picked = d.picked
        if (d.writing) writing = true
        if (d.text) free.text = d.text
    }
    onPickedChanged: saveDraft()
    onWritingChanged: saveDraft()
    spacing: 8

    RowLayout { // the host a network request is about (switchboard-core: internal/core/netask.go)
        visible: !!card.network
        Layout.fillWidth: true
        spacing: 8
        Icon {
            Layout.alignment: Qt.AlignVCenter
            name: "globe"; size: 16; color: Ui.strong
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: card.network ? card.network.host || "" : ""
            color: Ui.strong
            font.pixelSize: Ui.fontLarge
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
        }
    }

    Text { // (agent-written: only its artifact links and known chats' ids are links)
        objectName: "askQuestion"
        textFormat: Text.StyledText
        Layout.fillWidth: true
        text: (markdown.revision, markdown.linked(card.question, backend.artifacts))
        linkColor: Ui.link
        onLinkActivated: (link) => card.linkActivated(link)
        LinkCursor {}
        color: card.closed ? Ui.muted : Ui.strong
        font.pixelSize: Ui.fontLarge
        font.weight: Font.Medium
        wrapMode: Text.Wrap
        lineHeight: 1.15
    }

    // ---- options ----
    Repeater {
        model: !card.closed && (card.kind === "choice" || card.kind === "multi") ? card.options : []
        Rectangle {
            id: opt
            required property var modelData
            readonly property bool onItsWay: card.kind === "choice" && card.sending === modelData.label
            readonly property bool isChosen: card.asking ? card.picked.indexOf(modelData.label) >= 0 || onItsWay : card.chosen.indexOf(modelData.label) >= 0
            Layout.fillWidth: true
            implicitHeight: optRow.implicitHeight + 18
            radius: Ui.rowCorner
            color: isChosen || (optHover.hovered && card.open) ? Ui.fillHot : Ui.fill
            opacity: card.open || isChosen || (!card.sent && card.asking) ? 1 : 0.45
            Behavior on color { ColorAnimation { duration: Ui.fast } }
            // keyboard: Tab to an option, Space or Enter to pick it
            activeFocusOnTab: card.open
            function act() { card.kind === "choice" ? card.send(modelData.label) : card.toggle(modelData.label) }
            Keys.onSpacePressed: act()
            Keys.onReturnPressed: act()
            Accessible.role: card.kind === "choice" ? Accessible.RadioButton : Accessible.CheckBox
            Accessible.name: modelData.label
            Accessible.description: modelData.description || ""
            Accessible.checkable: true
            Accessible.checked: isChosen
            Rectangle { // focus ring
                anchors.fill: parent
                anchors.margins: -3
                radius: parent.radius + 3
                color: "transparent"
                border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.7)
                border.width: 2
                visible: opt.activeFocus
            }
            RowLayout {
                id: optRow
                x: 12; y: 9
                width: parent.width - 24
                spacing: 11
                Rectangle { // radio for one, box for several
                    Layout.alignment: Qt.AlignTop
                    Layout.topMargin: 2
                    width: 15; height: 15
                    radius: card.kind === "choice" ? height / 2 : height / 4
                    color: opt.isChosen ? Ui.accent : "transparent"
                    border.color: opt.isChosen ? Ui.accent : Ui.mutedOn(opt.isChosen || optHover.hovered)
                    border.width: 1.5
                    Icon {
                        anchors.centerIn: parent
                        visible: opt.isChosen && card.kind === "multi"
                        name: "check"; size: 12; color: Ui.accentText
                    }
                    Rectangle {
                        anchors.centerIn: parent
                        visible: opt.isChosen && card.kind === "choice"
                        width: 5; height: 5; radius: height / 2; color: Ui.accentText
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    RowLayout {
                        spacing: 8
                        Text {
                            objectName: "askOptionLabel"
                            Layout.fillWidth: true
                            Layout.maximumWidth: Math.ceil(implicitWidth) // (a layout may round it down: the last letter would wrap)
                            textFormat: Text.PlainText
                            text: opt.modelData.label
                            color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                            wrapMode: Text.Wrap
                        }
                        Chip { visible: !!opt.modelData.recommended; Layout.alignment: Qt.AlignTop; text: qsTr("Recommended"); tint: Ui.accentInk }
                        Item { Layout.fillWidth: true }
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        visible: !!opt.modelData.description
                        text: opt.modelData.description || ""
                        color: Ui.mutedOn(opt.isChosen || optHover.hovered)
                        font.pixelSize: Ui.fontBody
                        wrapMode: Text.Wrap
                    }
                }
            }
            Spinner { objectName: "askSending"; anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; running: opt.onItsWay; size: 14 }
            HoverHandler { id: optHover; enabled: card.open; cursorShape: Qt.PointingHandCursor }
            TapHandler { enabled: card.open; onTapped: opt.act() }
        }
    }

    // ---- the actions: yes / no, send what's ticked, or answer in one's own words ----
    RowLayout {
        visible: card.asking && (card.kind === "confirm" || card.kind === "multi" || (card.otherAllowed && !card.writing))
        enabled: card.open
        spacing: 8
        PrimaryButton { visible: card.kind === "confirm"; text: qsTr("Yes"); busy: card.sending === "Yes"; onClicked: card.send("Yes") }
        PrimaryButton { visible: card.kind === "confirm"; text: qsTr("No"); quiet: true; busy: card.sending === "No"; onClicked: card.send("No") }
        PrimaryButton {
            visible: card.kind === "multi"
            enabled: card.picked.length > 0
            busy: card.sent && card.sending === card.picked.join("\n")
            text: card.picked.length > 1 ? qsTr("Send %1 choices").arg(card.picked.length) : qsTr("Send")
            onClicked: card.send(card.picked.join("\n"))
        }
        Text {
            textFormat: Text.PlainText
            Layout.leftMargin: card.kind === "choice" ? 0 : 6
            visible: card.otherAllowed && !card.writing
            text: qsTr("Something else…")
            opacity: card.sent ? 0.45 : 1
            color: otherHover.hovered || activeFocus ? Ui.strong : Ui.link
            font.pixelSize: Ui.fontBody
            font.underline: activeFocus
            activeFocusOnTab: card.open
            function act() { card.write() }
            FocusRing {}
            Keys.onSpacePressed: act()
            Keys.onReturnPressed: act()
            Accessible.role: Accessible.Button
            Accessible.name: text
            HoverHandler { id: otherHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: parent.act() }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        visible: card.asking && card.writing
        enabled: card.open
        spacing: 8
        Field {
            id: free
            Layout.fillWidth: true
            placeholderText: card.kind === "text" ? qsTr("Your answer") : card.kind === "multi" ? qsTr("Your own (sent with what's ticked)") : qsTr("Your own answer")
            onAccepted: card.sendOwn(text)
            onTextEdited: card.saveDraft()
        }
        PrimaryButton { text: qsTr("Answer"); enabled: free.text.trim() !== ""; busy: card.sent && !(card.kind === "multi" && card.sending === card.picked.join("\n")); onClicked: card.sendOwn(free.text) }
    }

    // ---- closed without an answer: what the choices were, and why it's closed ----
    Repeater {
        model: card.closed ? card.options : []
        Text {
            required property var modelData
            objectName: "askClosedOption"
            Layout.fillWidth: true
            Layout.leftMargin: 2
            textFormat: Text.PlainText
            text: "\u2022  " + modelData.label
            color: Ui.muted
            font.pixelSize: Ui.fontBody
            wrapMode: Text.Wrap
        }
    }
    RowLayout {
        visible: card.closed
        Layout.fillWidth: true
        Layout.topMargin: 2
        spacing: 8
        Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 1; name: "ban"; size: 14; color: Ui.muted }
        Text {
            objectName: "askClosed"
            Layout.fillWidth: true
            textFormat: Text.PlainText
            text: {
                const what = ({ agent: qsTr("Withdrawn by the agent"), coordinator: qsTr("Closed by the coordinator"),
                                stopped: qsTr("Closed when the chat was stopped"), done: qsTr("Closed when the chat was marked done"),
                                ended: qsTr("Closed when the agent ended") })[card.closedBy] || qsTr("No longer waiting for an answer")
                return card.closedWhy !== "" ? what + ": " + card.closedWhy : what
            }
            color: Ui.strong
            font.pixelSize: Ui.fontBody
            wrapMode: Text.Wrap
        }
    }

    // ---- answered ----
    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        visible: !card.pending && card.answer !== "" && (card.viaOperator || card.kind === "text" || card.kind === "confirm" || card.chosen.some(c => !card.options.some(o => o.label === c)))
        text: (card.viaOperator ? qsTr("Answered via Operator: %1") : qsTr("You answered: %1")).arg(card.answer)
        color: Ui.muted
        font.pixelSize: Ui.fontBody
        wrapMode: Text.Wrap
    }
}
