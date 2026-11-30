import QtQuick
import QtQuick.Layouts

// The agent's answer to a review comment, in the chat: which comment (a chip that opens the
// diff there), whether it resolved it, and what it said.
Item {
    id: rr
    property var meta: ({}) // the review_reply event: {comment, repo, path, side, line_start, line_end, text, resolved, about}
    property string text: ""
    implicitHeight: col.implicitHeight + 4

    ColumnLayout {
        id: col
        width: parent.width
        spacing: 6
        RowLayout {
            spacing: 8
            Icon { name: "message-square-reply"; size: 15; color: Ui.agent }
            Text { textFormat: Text.PlainText; text: qsTr("Replied on"); color: Ui.muted; font.pixelSize: Ui.fontSmall + 1 }
            ReviewCard {
                replyTo: rr.meta
                chipOnly: true
            }
            Chip {
                visible: rr.meta.resolved === true
                text: qsTr("Resolved")
                icon: "check"
                tint: Ui.ok
                filled: true
            }
        }
        Text {
            Layout.fillWidth: true
            leftPadding: 23
            visible: (rr.meta.about || "") !== ""
            textFormat: Text.PlainText
            text: "“" + (rr.meta.about || "").split("\n")[0] + "”"
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
            font.italic: true
            elide: Text.ElideRight
        }
        TextEdit {
            Layout.fillWidth: true
            leftPadding: 23
            readOnly: true
            selectByMouse: true
            selectionColor: Ui.selection
            textFormat: TextEdit.RichText
            wrapMode: Text.Wrap
            color: Ui.text
            font.pixelSize: Ui.fontBody + 1
            text: (theme.accent, markdown.revision, markdown.render(rr.text, Ui.fontBody + 1))
            onLinkActivated: (link) => backend.openLink(link)
            LinkCursor {}
        }
    }
}
