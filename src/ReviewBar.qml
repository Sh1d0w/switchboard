import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts

// The review being written, floating over the diff while it has comments: how many, an
// optional overall message, Send to agent (Ctrl+Enter in the message) and Discard. The count
// jumps to the drafts one by one.
Item {
    id: bar
    readonly property int count: Review.drafts.length
    readonly property int repos: new Set(Review.drafts.map(d => d.repo)).size
    property bool shown: count > 0
    property bool busy: false
    property int nextDraft: 0
    signal jumpTo(var comment)
    implicitHeight: card.height + 24

    // slides up into place, and away once the review is sent or discarded
    opacity: shown ? 1 : 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
    transform: Translate { y: bar.shown ? 0 : 24; Behavior on y { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } } }

    // Unsent text (an open box in any file, a draft edit not saved) asks once before the review
    // goes without it: the button says what's left, a second press sends.
    property var leftBehind: []
    function send() {
        if (busy || count === 0) return
        const left = Review.unfinished()
        if (left.length && leftBehind.length === 0) { leftBehind = left; forget.restart(); return }
        leftBehind = []
        busy = true
        Review.sendReview((err) => { busy = false })
    }
    Timer { id: forget; interval: 5000; onTriggered: bar.leftBehind = [] }

    SoftShadow {
        anchors.fill: card
        radius: card.radius
        offsetY: 6
        blur: 24
        color: Qt.rgba(0, 0, 0, 0.4)
    }
    Rectangle {
        id: card
        anchors.horizontalCenter: parent.horizontalCenter
        y: 8
        width: Math.min(parent.width - 24, 560)
        height: col.implicitHeight + 20
        radius: Math.max(Ui.radius, 12)
        color: Ui.raised
        border.color: msg.activeFocus ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.7) : Ui.line
        Behavior on border.color { ColorAnimation { duration: Ui.normal } }
        Behavior on height { NumberAnimation { duration: Ui.fast; easing.type: Easing.OutCubic } }

        ColumnLayout {
            id: col
            x: 12
            y: 10
            width: parent.width - 24
            spacing: 8

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Rectangle { // the count: jumps to the drafts in turn
                    implicitWidth: countRow.implicitWidth + 16
                    implicitHeight: 26
                    radius: 13
                    color: ch.hovered ? Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.26) : Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.16)
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                    Row {
                        id: countRow
                        anchors.centerIn: parent
                        spacing: 6
                        Icon { name: "message-square-text"; size: 14; color: Ui.warn; anchors.verticalCenter: parent.verticalCenter }
                        Text {
                            textFormat: Text.PlainText
                            anchors.verticalCenter: parent.verticalCenter
                            text: bar.count === 1 ? qsTr("1 comment") : qsTr("%1 comments").arg(bar.count)
                            color: Qt.lighter(Ui.warn, 1.1)
                            font.pixelSize: Ui.fontSmall + 1
                            font.weight: Font.DemiBold
                            Behavior on text { SequentialAnimation { NumberAnimation { target: countRow; property: "scale"; to: 1.12; duration: 90 } NumberAnimation { target: countRow; property: "scale"; to: 1; duration: 160 } } }
                        }
                    }
                    HoverHandler { id: ch; cursorShape: Qt.PointingHandCursor }
                    function jump() {
                        const d = Review.drafts
                        if (!d.length) return
                        bar.jumpTo(d[bar.nextDraft % d.length])
                        bar.nextDraft++
                    }
                    TapHandler { onTapped: parent.jump() }
                    KeyPress { corner: 13; onPressed: parent.jump() }
                    ToolTip.visible: ch.hovered
                    ToolTip.delay: 600
                    ToolTip.text: qsTr("Your review's comments, not sent yet. Click to go to each.")
                }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    text: bar.repos > 1 ? qsTr("for the agent, in %1 repositories").arg(bar.repos) : qsTr("for the agent")
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall + 1
                }
                ConfirmButton {
                    text: qsTr("Discard")
                    confirmText: qsTr("Discard all?")
                    implicitHeight: 30
                    enabled: !bar.busy
                    onConfirmed: Review.discard()
                }
                PrimaryButton {
                    text: bar.leftBehind.length ? qsTr("Send without %1?").arg(bar.leftBehind.join(", ")) : qsTr("Send to agent")
                    tone: bar.leftBehind.length ? Ui.warn : Ui.accent
                    icon: "send"
                    implicitHeight: 30
                    busy: bar.busy
                    onClicked: bar.send()
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    ToolTip.text: qsTr("Send all %1 to the agent as one message (Ctrl+Enter in the message)").arg(bar.count)
                }
            }

            Rectangle { // the overall message (optional)
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(Math.max(msg.implicitHeight, 18), 120) + 14
                radius: Math.max(Ui.smallRadius, 6)
                color: Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.55)
                border.color: Ui.line
                Behavior on Layout.preferredHeight { NumberAnimation { duration: Ui.fast; easing.type: Easing.OutCubic } }
                Flickable {
                    anchors.fill: parent
                    anchors.margins: 7
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar {}
                    TextArea.flickable: TextArea {
                        id: msg
                        Keys.onTabPressed: (e) => Ui.tabOn(msg, true, e)
                        Keys.onBacktabPressed: (e) => Ui.tabOn(msg, false, e)
                        text: Review.overall
                        onTextChanged: if (Review.overall !== text) Review.overall = text
                        color: Ui.strong
                        font.pixelSize: Ui.fontBody
                        wrapMode: TextEdit.Wrap
                        background: null
                        readOnly: bar.busy
                        leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
                        Text {
                            textFormat: Text.PlainText
                            visible: msg.text === "" && !msg.preeditText
                            text: qsTr("Overall message (optional)")
                            color: Ui.muted
                            font: msg.font
                        }
                        Keys.onPressed: (e) => {
                            if ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter) && (e.modifiers & Qt.ControlModifier)) { bar.send(); e.accepted = true }
                        }
                    }
                }
            }
            ReviewGrants {
                text: Review.overall + " " + Review.drafts.map(d => d.body).join(" ")
            }
        }
    }
}
