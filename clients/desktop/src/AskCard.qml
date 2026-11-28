import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// An agent's question, answered with the control that fits it: one of a few described
// options (a click answers), several of them (tick, then send), yes or no, or free text.
// "Something else" lets the user answer in their own words unless the agent ruled it out.
// Once answered, the choice stays visible.
ColumnLayout {
    id: card
    property string itemId: ""
    property string question: ""
    property var ask: ({ kind: "text", options: [], allow_other: true })
    property bool pending: true
    property string answer: ""

    readonly property string kind: ask && ask.kind ? ask.kind : "text"
    readonly property var options: ask && ask.options ? ask.options : []
    readonly property bool otherAllowed: kind === "text" || !ask || ask.allow_other !== false
    readonly property var chosen: answer === "" ? [] : answer.split("; ")
    property var picked: [] // multi: labels ticked so far
    property bool writing: kind === "text" // the free answer field is open

    function send(text) { if (text.trim() !== "") backend.answer(itemId, text.trim()) }
    function toggle(label) {
        const p = picked.slice()
        const i = p.indexOf(label)
        if (i >= 0) p.splice(i, 1); else p.push(label)
        picked = p
    }
    spacing: 8

    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        text: card.question
        color: Ui.strong
        font.pixelSize: Ui.fontBody + 1
        font.weight: Font.Medium
        wrapMode: Text.Wrap
        lineHeight: 1.15
    }

    // ---- options ----
    Repeater {
        model: card.kind === "choice" || card.kind === "multi" ? card.options : []
        Rectangle {
            id: opt
            required property var modelData
            readonly property bool isChosen: card.pending ? card.picked.indexOf(modelData.label) >= 0 : card.chosen.indexOf(modelData.label) >= 0
            Layout.fillWidth: true
            implicitHeight: optRow.implicitHeight + 18
            radius: Math.max(Ui.smallRadius, 6)
            color: isChosen ? Ui.accentSoft : optHover.hovered && card.pending ? Ui.selection : "transparent"
            border.color: isChosen ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.6) : optHover.hovered && card.pending ? Qt.rgba(Ui.lineBase.r, Ui.lineBase.g, Ui.lineBase.b, 0.95) : Ui.line
            opacity: card.pending || isChosen ? 1 : 0.45
            Behavior on color { ColorAnimation { duration: Ui.fast } }
            Behavior on border.color { ColorAnimation { duration: Ui.fast } }
            RowLayout {
                id: optRow
                x: 12; y: 9
                width: parent.width - 24
                spacing: 11
                Rectangle { // radio for one, box for several
                    Layout.alignment: Qt.AlignTop
                    Layout.topMargin: 2
                    width: 15; height: 15
                    radius: card.kind === "choice" ? 7.5 : Math.min(3, Ui.smallRadius + 1)
                    color: opt.isChosen ? Ui.accent : "transparent"
                    border.color: opt.isChosen ? Ui.accent : Ui.muted
                    border.width: 1.5
                    Text {
                        textFormat: Text.PlainText
                        anchors.centerIn: parent
                        visible: opt.isChosen && card.kind === "multi"
                        text: "✓"; color: Ui.accentText; font.pixelSize: 11; font.bold: true
                    }
                    Rectangle {
                        anchors.centerIn: parent
                        visible: opt.isChosen && card.kind === "choice"
                        width: 5; height: 5; radius: 2.5; color: Ui.accentText
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    RowLayout {
                        spacing: 8
                        Text { textFormat: Text.PlainText; text: opt.modelData.label; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                        Chip { visible: !!opt.modelData.recommended; text: qsTr("Recommended"); tint: Ui.accent; filled: true }
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        visible: !!opt.modelData.description
                        text: opt.modelData.description || ""
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall + 1
                        wrapMode: Text.Wrap
                    }
                }
            }
            HoverHandler { id: optHover; enabled: card.pending; cursorShape: Qt.PointingHandCursor }
            TapHandler {
                enabled: card.pending
                onTapped: card.kind === "choice" ? card.send(opt.modelData.label) : card.toggle(opt.modelData.label)
            }
        }
    }

    // ---- the actions: yes / no, send what's ticked, or answer in one's own words ----
    RowLayout {
        visible: card.pending && (card.kind === "confirm" || card.kind === "multi" || (card.otherAllowed && !card.writing))
        spacing: 8
        PrimaryButton { visible: card.kind === "confirm"; text: qsTr("Yes"); onClicked: card.send("Yes") }
        PrimaryButton { visible: card.kind === "confirm"; text: qsTr("No"); quiet: true; onClicked: card.send("No") }
        PrimaryButton {
            visible: card.kind === "multi"
            enabled: card.picked.length > 0
            text: card.picked.length > 1 ? qsTr("Send %1 choices").arg(card.picked.length) : qsTr("Send")
            onClicked: card.send(card.picked.join("\n"))
        }
        Text {
            textFormat: Text.PlainText
            Layout.leftMargin: card.kind === "choice" ? 0 : 6
            visible: card.otherAllowed && !card.writing
            text: qsTr("Something else…")
            color: otherHover.hovered ? Ui.strong : Ui.link
            font.pixelSize: Ui.fontSmall + 1
            HoverHandler { id: otherHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: { card.writing = true; free.forceActiveFocus() } }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        visible: card.pending && card.writing
        spacing: 8
        Field {
            id: free
            Layout.fillWidth: true
            placeholderText: card.kind === "text" ? qsTr("Your answer") : qsTr("Your own answer")
            onAccepted: card.send(text)
        }
        PrimaryButton { text: qsTr("Answer"); enabled: free.text.trim() !== ""; onClicked: card.send(free.text) }
    }

    // ---- answered ----
    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        visible: !card.pending && card.answer !== "" && (card.kind === "text" || card.kind === "confirm" || card.chosen.some(c => !card.options.some(o => o.label === c)))
        text: qsTr("You answered: %1").arg(card.answer)
        color: Ui.muted
        font.pixelSize: Ui.fontSmall + 1
        wrapMode: Text.Wrap
    }
}
