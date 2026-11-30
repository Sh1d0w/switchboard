import QtQuick

// An agent's answer: prose as styled rich text, and each code block as a CodeBlock.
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
    property int fontSize: Ui.fontBody + 1
    // identifies the message, so its code blocks' folding and wrapping outlive its items
    // ("" = they don't)
    property string stateKey: ""
    implicitHeight: column.implicitHeight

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
            for (const role of ["kind", "html", "lang", "label", "code", "closed", "lines"])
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
                required property string html
                required property string lang
                required property string label
                required property string code
                required property bool closed
                required property int lines
                width: column.width
                sourceComponent: kind === "code" ? codeC : proseC
                readonly property rect caret: item ? Qt.rect(item.x + item.caret.x, item.y + item.caret.y,
                                                             item.caret.width, item.caret.height) : Qt.rect(0, 0, 0, 0)

                Component {
                    id: proseC
                    TextEdit {
                        readonly property rect caret: positionToRectangle(length)
                        width: seg.width
                        text: seg.html
                        textFormat: TextEdit.RichText
                        color: Ui.text
                        font.pixelSize: root.fontSize
                        wrapMode: Text.Wrap
                        readOnly: true
                        selectByMouse: true
                        selectionColor: Ui.selection
                        onLinkActivated: (link) => backend.openLink(link)
                        // a link (a web page, an artifact, a chat named by its id) looks clickable
                        HoverHandler { cursorShape: parent.hoveredLink !== "" ? Qt.PointingHandCursor : Qt.IBeamCursor }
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

    property Item last: null
    Rectangle {
        // the caret sits after the last character of the last segment, not at the widest line
        readonly property rect end: root.last ? Qt.rect(root.last.x + root.last.caret.x, root.last.y + root.last.caret.y,
                                                         root.last.caret.width, root.last.caret.height) : Qt.rect(0, 0, 0, 15)
        visible: root.streaming
        width: 7; height: 15; radius: 1
        color: Ui.accent
        x: Math.min(end.x + 3, root.width - 8)
        y: end.y + Math.max(0, end.height - 15)
        SequentialAnimation on opacity {
            running: root.streaming; loops: Animation.Infinite
            NumberAnimation { to: 0.15; duration: 480 }
            NumberAnimation { to: 1; duration: 480 }
        }
    }
}
