import QtQuick

// One code block of an answer: a quiet surface a shade darker than the chat, a header with
// the language and a copy button, and highlighted monospace code whose long lines wrap
// (at a word's end when they can, anywhere in a longer word), so it never scrolls sideways.
// Long blocks fold to their first 20 lines (as they show, wrapped) with "Show all", also
// while they stream in, so nothing jumps when the block closes.
//   CodeBlock { code: "go build ./..."; lang: "bash"; label: "bash" }
Rectangle {
    id: block
    property string code: ""
    property string lang: ""
    property string label: "" // the header's name for the language (markdown.segments' label)
    property bool closed: true
    property bool live: false // the answer is still streaming
    property int lines: 1
    property bool expanded: false
    // where folding is kept for the session ("" = not kept), see CodeState
    property string stateKey: ""

    readonly property int fold: 20 // lines shown folded
    // more lines than that, in the code or as they show wrapped
    readonly property bool tall: lines > fold || edit.lineCount > fold
    readonly property bool growing: live && !closed
    readonly property bool folded: tall && !expanded
    // a folded block holds only its first lines of code; long ones may still wrap past the fold
    readonly property bool cut: lines > fold && !expanded
    // the height of the first `fold` lines as they show (once the text is in and laid out)
    readonly property real foldHeight: (edit.filled, edit.width, edit.contentHeight, edit.topPadding + markdown.linesHeight(edit.textDocument, fold) + edit.bottomPadding)
    // where the streaming caret goes, in block coordinates: after the last character, or
    // after the line count when the end is folded away
    readonly property rect caret: {
        if (folded && footer.item)
            return Qt.rect(footer.x + footer.item.row.x + footer.item.row.width + 2, footer.y + footer.item.row.y, 0, footer.item.row.height)
        // (once the new text is in and laid out: `length` changes while it's being replaced)
        const r = (edit.filled, edit.width, edit.contentWidth, edit.contentHeight, edit.positionToRectangle(edit.length))
        return Qt.rect(view.x + edit.x + r.x, view.y + edit.y + r.y, r.width, r.height)
    }

    function restore() {
        const s = CodeState.get(stateKey)
        if (s)
            expanded = s.expanded
        else if (expanded)
            save() // a streamed block's key settles when it closes: keep what was chosen
    }
    function save() { CodeState.put(stateKey, { expanded: expanded }) }
    onStateKeyChanged: restore()
    onExpandedChanged: save()
    Component.onCompleted: restore()

    implicitHeight: header.height + view.height + (tall ? footer.height : 0)
    radius: Ui.rowCorner
    color: Ui.sidebar
    border.color: Qt.rgba(Ui.lineBase.r, Ui.lineBase.g, Ui.lineBase.b, 0.4)

    FontMetrics { id: metrics; font.family: Ui.mono; font.pixelSize: Ui.fontBody }

    Item {
        id: header
        width: parent.width
        height: 34
        Text {
            anchors.left: parent.left
            anchors.leftMargin: 14
            anchors.right: actions.left
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText // the language comes from the agent
            text: block.label
            color: Ui.muted
            font.pixelSize: Ui.fontLarge
            font.capitalization: Font.SmallCaps
            font.letterSpacing: 0.8
            font.weight: Font.Medium
            elide: Text.ElideRight
        }
        CopyButton {
            id: actions
            anchors.right: parent.right
            anchors.rightMargin: 5
            anchors.verticalCenter: parent.verticalCenter
            text: block.code
            labelled: true
        }
        Rectangle {
            anchors.bottom: parent.bottom
            x: 1
            width: parent.width - 2
            height: 1
            color: Qt.rgba(Ui.lineBase.r, Ui.lineBase.g, Ui.lineBase.b, 0.28)
        }
    }

    // (clipped where a folded block ends; the code never scrolls: the chat does)
    Item {
        id: view
        x: 1
        y: header.height
        width: parent.width - 2
        height: block.folded ? block.foldHeight : edit.height
        clip: true

        TextEdit {
            id: edit
            width: view.width
            topPadding: 10
            bottomPadding: 12
            leftPadding: 14
            rightPadding: 14
            textFormat: TextEdit.RichText // the highlighter's colours; no links, no images
            // Filled in from C++ with a copy of the highlighted document (no `text`, no HTML):
            // again when the theme changes (revision); a folded block lays out only what
            // shows; a block still streaming is highlighted on every update, not cached.
            readonly property int filled: (markdown.revision, markdown.fillCode(textDocument, block.code, block.lang, block.cut ? block.fold : 0, !block.growing))
            color: Ui.text
            font.family: Ui.mono
            font.pixelSize: Ui.fontBody
            // the line breaks are the code's; a line too long for the block goes on below
            // (Copy and a selection give the code as written, without these breaks)
            wrapMode: TextEdit.Wrap
            tabStopDistance: metrics.averageCharacterWidth * 4
            readOnly: true
            selectByMouse: true
            selectionColor: Ui.selection
            selectedTextColor: Ui.strong
        }
    }

    // the folded part fades out under "Show all" (this and the footer are made only for a
    // long block: most are short, and the transcript makes blocks again as it scrolls)
    Loader {
        active: block.folded
        x: view.x
        width: view.width
        height: 44
        anchors.bottom: view.bottom
        sourceComponent: Rectangle {
            gradient: Gradient {
                GradientStop { position: 0; color: Qt.rgba(block.color.r, block.color.g, block.color.b, 0) }
                GradientStop { position: 1; color: block.color }
            }
        }
    }

    Loader {
        id: footer
        active: block.tall
        y: view.y + view.height
        width: parent.width
        height: 32
        sourceComponent: Item {
            readonly property Item row: footerRow
            Rectangle {
                x: 1
                width: parent.width - 2
                height: 1
                color: Qt.rgba(Ui.lineBase.r, Ui.lineBase.g, Ui.lineBase.b, block.folded ? 0 : 0.28)
            }
            Row {
                id: footerRow
                anchors.centerIn: parent
                spacing: 6
                Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: block.expanded ? "chevron-up" : "chevron-down"
                    size: 14
                    color: moreHover.hovered ? Ui.strong : Ui.muted
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: block.expanded ? qsTr("Show less") : block.lines > block.fold ? qsTr("Show all %1 lines").arg(block.lines) : qsTr("Show all")
                    color: moreHover.hovered ? Ui.strong : Ui.muted
                    font.pixelSize: Ui.fontSmall
                    font.features: { "tnum": 1 }
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                }
            }
            HoverHandler { id: moreHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: block.expanded = !block.expanded }
        }
    }
}
