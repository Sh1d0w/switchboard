import QtQuick

// Finished markdown as one selectable text, tables and code in it too (an agent's answer in the
// chat is a RichMessage, in segments).
//   MarkdownText { width: 640; md: report; onLinkActivated: (link) => backend.openLink(link) }
TextEdit {
    property string md: ""
    property int fontSize: Ui.fontBody
    property bool keep: true // (false for a text that changes, or a large one shown once: not cached)
    property bool noLinks: false // Operator's: no link leads out (RichMessage.noLinks)
    // Filled in from C++ with a copy of the rendered document, again when the theme or the chats'
    // titles (revision), the markdown or the size changes. Never through `text`: Qt draws one of
    // over 10000 characters only where it is in view, and scrolled back up it stops at a table,
    // so what is above the table stays blank.
    readonly property int filled: (markdown.revision, markdown.fill(textDocument, md, fontSize, keep, noLinks))
    textFormat: TextEdit.RichText
    color: Ui.text
    font.pixelSize: fontSize
    wrapMode: TextEdit.Wrap
    readOnly: true
    selectByMouse: true
    selectionColor: Ui.selection
    LinkCursor {}
}
