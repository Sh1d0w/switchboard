import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A code review in the chat, on the user's side: its overall message and each comment with
// a file:line chip that opens the Changes panel at that line (and its state there now).
// With replyTo instead, the chip of the comment a user's message replies to.
Item {
    id: rc
    property var review: null   // {id, comments: [{id, repo, path, side, line_start, line_end, body}]}
    property var replyTo: null  // {comment, repo, path, side, line_start, line_end}
    property string text: ""    // the overall message
    property real maxWidth: 560
    property bool chipOnly: false // (replyTo: just the chip)
    implicitWidth: review ? bubble.width : replyRow.implicitWidth
    implicitHeight: review ? bubble.height : replyRow.implicitHeight

    // where a comment is now (it may have moved with its code) and its state
    function live(c) { return (Review.comments.find(x => x.id === (c.id || c.comment)) || null) }

    component RefChip: Rectangle {
        id: chip
        property var c: ({})
        readonly property var now: rc.live(c)
        readonly property var at: now || c
        implicitWidth: chipRow.implicitWidth + 14
        implicitHeight: 22
        radius: 6
        color: ch.hovered ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.24) : Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.12)
        border.color: chip.activeFocus ? Ui.accent : "transparent"
        activeFocusOnTab: true
        Behavior on color { ColorAnimation { duration: Ui.fast } }
        Row {
            id: chipRow
            anchors.centerIn: parent
            spacing: 5
            Rectangle { // its state now: open, replied, resolved
                anchors.verticalCenter: parent.verticalCenter
                visible: chip.now !== null
                width: 7; height: 7; radius: 3.5
                color: chip.now ? Review.stateTint(chip.now) : "transparent"
            }
            Icon { anchors.verticalCenter: parent.verticalCenter; name: "file-code"; size: 12; color: Ui.accent }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: Review.shortRef(chip.at)
                color: Ui.strong
                font.family: Ui.mono
                font.pixelSize: Ui.fontSmall
            }
        }
        function open() { Review.reveal(at.repo, at.path, at.side, at.line_end, at.id || c.comment || "") }
        HoverHandler { id: ch; cursorShape: Qt.PointingHandCursor }
        TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: chip.open() }
        Keys.onReturnPressed: chip.open()
        Keys.onSpacePressed: chip.open()
        // (a file name from the repository: shown as plain text, whatever it holds)
        ToolTip {
            id: tt
            visible: ch.hovered
            delay: 500
            text: qsTr("Open %1 at %2 in Changes").arg(chip.at.path).arg(Review.lineLabel(chip.at))
            contentItem: Text { text: tt.text; textFormat: Text.PlainText; font: tt.font; wrapMode: Text.Wrap; color: Ui.strong }
        }
    }

    // ---- a review ----
    Rectangle {
        id: bubble
        visible: rc.review !== null
        anchors.right: parent.right
        width: Math.min(rc.maxWidth, Math.max(col.implicitWidth, 280) + 32)
        height: col.implicitHeight + 24
        radius: Math.max(Ui.radius, 16)
        color: Ui.accentSoft
        border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.25)
        ColumnLayout {
            id: col
            x: 16
            y: 12
            width: parent.width - 32
            spacing: 10
            RowLayout {
                spacing: 8
                Icon { name: "message-square-diff"; size: 15; color: Ui.accent }
                Text {
                    textFormat: Text.PlainText
                    text: {
                        const n = rc.review ? rc.review.comments.length : 0
                        return n === 1 ? qsTr("Code review · 1 comment") : qsTr("Code review · %1 comments").arg(n)
                    }
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody
                    font.weight: Font.DemiBold
                }
            }
            TextEdit {
                Layout.fillWidth: true
                Layout.maximumWidth: rc.maxWidth - 32
                visible: rc.text !== ""
                text: rc.text
                readOnly: true
                selectByMouse: true
                selectionColor: Ui.selection
                color: Ui.strong
                font.pixelSize: Ui.fontBody
                wrapMode: Text.Wrap
            }
            Repeater {
                model: rc.review ? rc.review.comments : []
                delegate: ColumnLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 4
                    RefChip { c: modelData }
                    Text {
                        Layout.fillWidth: true
                        Layout.maximumWidth: rc.maxWidth - 32
                        leftPadding: 2
                        textFormat: Text.PlainText
                        text: modelData.body
                        color: Ui.text
                        font.pixelSize: Ui.fontBody
                        wrapMode: Text.Wrap
                        maximumLineCount: 4
                        elide: Text.ElideRight
                    }
                }
            }
        }
    }

    // ---- a reply on one comment ----
    Row {
        id: replyRow
        visible: rc.replyTo !== null && rc.review === null
        anchors.right: parent.right
        spacing: 6
        Icon { visible: !rc.chipOnly; anchors.verticalCenter: parent.verticalCenter; name: "corner-down-right"; size: 13; color: Ui.muted }
        Text { visible: !rc.chipOnly; anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText; text: qsTr("Reply on"); color: Ui.muted; font.pixelSize: Ui.fontSmall }
        RefChip { c: rc.replyTo || ({}) }
    }
}
