import QtQuick

// An agent's answer: prose as styled rich text, each code block as a CodeBlock and each
// table as a TableBlock (indented as deep as the list it is in).
// While the answer streams it is re-split a few times a second (not on every token), and
// the segments update in place, so a block keeps its scroll, selection and copy state; a
// blinking caret follows the end, inside an open code block too.
// Known limitation: each segment is its own text item, so a selection can't span from prose
// into a code block (the message's copy button copies all of it).
//   RichMessage { width: 640; text: msg.text; streaming: msg.streaming; stateKey: "…" }
Item {
    id: root
    property string text: ""
    property bool streaming: false
    property int fontSize: Ui.fontLarge
    // identifies the message, so its code blocks' folding outlives its items
    // ("" = they don't)
    property string stateKey: ""
    // Operator's text: nothing in it leads out of the app (Markdown::render's noLinks); its deep
    // links are buttons under it
    property bool noLinks: false
    implicitHeight: column.implicitHeight + (links.visible ? links.implicitHeight + 10 : 0)
    function activate(link) { root.noLinks ? backend.openInAppLink(link) : backend.openLink(link) }

    property string shown: text
    onTextChanged: streaming ? (throttle.running || throttle.start()) : (shown = text)
    onStreamingChanged: if (!streaming) { throttle.stop(); shown = text; sync() }
    onShownChanged: sync()
    Timer { id: throttle; interval: 120; onTriggered: root.shown = root.text }
    Connections { target: markdown; function onChanged() { root.sync() } } // the theme changed: new colours
    Component.onCompleted: if (segments.count === 0) sync() // (a text set at creation has synced already)

    ListModel { id: segments }

    // Applies the new segments to the model: only changed roles are set, rows are appended
    // or trimmed at the end, so existing items stay.
    function sync() {
        const list = markdown.segments(shown, fontSize, streaming)
        for (let i = 0; i < list.length; ++i) {
            const s = list[i]
            if (i >= segments.count) {
                segments.append(s)
                continue
            }
            const o = segments.get(i)
            for (const role of ["kind", "md", "keep", "lang", "label", "code", "closed", "lines", "indent"])
                if (o[role] !== s[role])
                    segments.setProperty(i, role, s[role])
        }
        if (segments.count > list.length)
            segments.remove(list.length, segments.count - list.length)
    }

    Column {
        id: column
        width: parent.width
        Repeater {
            id: repeater
            model: segments
            onItemAdded: root.last = repeater.itemAt(repeater.count - 1)
            onItemRemoved: root.last = repeater.count > 0 ? repeater.itemAt(repeater.count - 1) : null
            delegate: Loader {
                id: seg
                required property int index
                required property string kind
                required property string md
                required property bool keep
                required property string lang
                required property string label
                required property string code
                required property bool closed
                required property int lines
                required property int indent
                width: column.width
                sourceComponent: kind === "code" ? codeC : kind === "table" ? tableC : proseC
                readonly property rect caret: item ? Qt.rect(item.x + item.caret.x, item.y + item.caret.y,
                                                             item.caret.width, item.caret.height) : Qt.rect(0, 0, 0, 0)

                Component {
                    id: proseC
                    TextEdit {
                        // (once the new text is in and laid out: `length` changes while it's
                        // being replaced)
                        readonly property rect caret: (filled, contentWidth, contentHeight, positionToRectangle(length))
                        width: seg.width
                        // The text is filled in from C++ with a copy of the rendered document
                        // (kept there): no `text`, so a row made again parses no HTML. Again
                        // when the theme (revision), the markdown or the size changes.
                        readonly property int filled: (markdown.revision, markdown.fill(textDocument, seg.md, root.fontSize, seg.keep, root.noLinks))
                        textFormat: TextEdit.RichText
                        color: Ui.text
                        font.pixelSize: root.fontSize
                        wrapMode: Text.Wrap
                        readOnly: true
                        selectByMouse: true
                        selectionColor: Ui.selection
                        onLinkActivated: (link) => root.activate(link)
                        LinkCursor {}
                    }
                }
                Component {
                    id: tableC
                    Item {
                        readonly property real above: seg.index === 0 ? 0 : 2
                        readonly property rect caret: Qt.rect(table.x + table.caret.x, above + table.caret.y, table.caret.width, table.caret.height)
                        width: seg.width
                        // room before the prose that follows; little at the end of the answer
                        implicitHeight: above + table.implicitHeight + (seg.index === repeater.count - 1 ? 4 : 16)
                        TableBlock {
                            id: table
                            x: seg.indent
                            y: parent.above
                            width: parent.width - seg.indent
                            height: implicitHeight
                            md: seg.md
                            keep: seg.keep
                            fontSize: Ui.fontBody
                            noLinks: root.noLinks
                        }
                    }
                }
                Component {
                    id: codeC
                    Item {
                        readonly property real above: seg.index === 0 ? 0 : 2
                        readonly property rect caret: Qt.rect(block.caret.x, above + block.caret.y, block.caret.width, block.caret.height)
                        width: seg.width
                        // room before the prose that follows; little at the end of the answer
                        implicitHeight: above + block.implicitHeight + (seg.index === repeater.count - 1 ? 4 : 16)
                        CodeBlock {
                            id: block
                            y: parent.above
                            width: parent.width
                            height: implicitHeight
                            code: seg.code
                            lang: seg.lang
                            label: seg.label
                            stateKey: root.stateKey !== "" ? root.stateKey + "/" + seg.index : ""
                            closed: seg.closed
                            lines: seg.lines
                            live: root.streaming
                        }
                    }
                }
            }
        }
    }

    // the deep links (Operator's): small buttons, each once, once the text is all there
    Flow {
        id: links
        y: column.implicitHeight + 10
        width: parent.width
        spacing: 6
        readonly property var list: root.noLinks && !root.streaming ? (markdown.revision, markdown.deepLinks(root.shown)) : []
        visible: list.length > 0
        Repeater {
            model: links.list
            delegate: Chip {
                required property var modelData
                objectName: "deepLink"
                readonly property string href: modelData.href
                text: modelData.label
                icon: modelData.icon
                tint: Ui.accentInk
                filled: true
                clickable: true
                implicitHeight: 26
                maximumWidth: links.width
                tip: modelData.label
                onClicked: backend.openDeepLink(modelData.href)
            }
        }
    }

    property Item last: null
    Rectangle {
        id: streamCaret
        // the caret sits after the last character of the last segment, not at the widest line
        readonly property rect end: root.last ? Qt.rect(root.last.x + root.last.caret.x, root.last.y + root.last.caret.y,
                                                         root.last.caret.width, root.last.caret.height) : Qt.rect(0, 0, 0, 15)
        visible: root.streaming
        width: 7; height: 15; radius: width / 2
        color: Ui.accent
        x: Math.min(end.x + 3, root.width - 8)
        y: end.y + Math.max(0, end.height - 15)
        SequentialAnimation on opacity {
            running: root.streaming && streamCaret.visible; loops: Animation.Infinite
            NumberAnimation { to: 0.15; duration: 480 }
            NumberAnimation { to: 1; duration: 480 }
        }
    }
}
