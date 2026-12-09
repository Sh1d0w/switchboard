import QtQuick
import QtQuick.Controls

// One code block of an answer: a quiet surface a shade darker than the chat, a header with
// the language and a copy button, and highlighted monospace code that scrolls sideways (or
// wraps, from the header). Long blocks fold to their first lines with "Show all", also while
// they stream in, so nothing jumps when the block closes.
//   CodeBlock { code: "go build ./..."; lang: "bash"; label: "bash" }
Rectangle {
    id: block
    property string code: ""
    property string lang: ""
    property string label: "" // the header's name for the language (markdown.segments' label)
    property bool closed: true
    property bool live: false // the answer is still streaming
    property int lines: 1
    property bool wrap: false
    property bool expanded: false
    // where folding and wrapping are kept for the session ("" = not kept), see CodeState
    property string stateKey: ""

    readonly property int fold: 20 // lines shown folded
    readonly property bool tall: lines > fold
    readonly property bool growing: live && !closed
    readonly property bool folded: tall && !expanded
    // where the streaming caret goes, in block coordinates: after the last character, or
    // after the line count when the end is folded away
    readonly property rect caret: {
        if (folded && footer.item)
            return Qt.rect(footer.x + footer.item.row.x + footer.item.row.width + 2, footer.y + footer.item.row.y, 0, footer.item.row.height)
        // (once the new text is in and laid out: `length` changes while it's being replaced)
        const r = (edit.filled, edit.width, edit.contentWidth, edit.contentHeight, edit.positionToRectangle(edit.length))
        return Qt.rect(view.x + edit.x - view.contentX + r.x, view.y + edit.y - view.contentY + r.y, r.width, r.height)
    }

    function restore() {
        const s = CodeState.get(stateKey)
        if (s) {
            expanded = s.expanded
            wrap = s.wrap
        } else if (expanded || wrap) {
            save() // a streamed block's key settles when it closes: keep what was chosen
        }
    }
    function save() { CodeState.put(stateKey, { expanded: expanded, wrap: wrap }) }
    onStateKeyChanged: restore()
    onExpandedChanged: save()
    onWrapChanged: save()
    Component.onCompleted: restore()

    implicitHeight: header.height + view.height + (tall ? footer.height : 0)
    radius: 8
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
            font.pixelSize: Ui.fontBody + 1
            font.capitalization: Font.SmallCaps
            font.letterSpacing: 0.8
            font.weight: Font.Medium
            elide: Text.ElideRight
        }
        Row {
            id: actions
            anchors.right: parent.right
            anchors.rightMargin: 5
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Loader { // (made only for a block that is wider than the chat, or wrapped)
                anchors.verticalCenter: parent.verticalCenter
                active: block.wrap || edit.implicitWidth > view.width + 1
                sourceComponent: IconButton {
                    implicitWidth: 26
                    implicitHeight: 26
                    icon: "text-wrap"
                    iconSize: 14
                    tint: Ui.muted
                    active: block.wrap
                    tip: block.wrap ? qsTr("Don't wrap lines") : qsTr("Wrap long lines")
                    onClicked: block.wrap = !block.wrap
                }
            }
            CopyButton {
                anchors.verticalCenter: parent.verticalCenter
                text: block.code
                labelled: true
            }
        }
        Rectangle {
            anchors.bottom: parent.bottom
            x: 1
            width: parent.width - 2
            height: 1
            color: Qt.rgba(Ui.lineBase.r, Ui.lineBase.g, Ui.lineBase.b, 0.28)
        }
    }

    Flickable {
        id: view
        x: 1
        y: header.height
        width: parent.width - 2
        height: edit.height
        contentWidth: edit.width
        contentHeight: edit.height
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        // scrolled by the wheel handler below and the scroll bar; a drag selects text
        interactive: false
        clip: true
        // a slim thumb, faint while idle so a wide block shows it scrolls
        ScrollBar.horizontal: ScrollBar {
            id: hbar
            policy: ScrollBar.AsNeeded
            height: 10
            padding: 3
            background: Item {}
            contentItem: Rectangle {
                implicitHeight: 4
                radius: 2
                color: Ui.muted
                opacity: hbar.size >= 1 ? 0 : hbar.pressed ? 0.9 : hbar.active || hbar.hovered ? 0.65 : 0.3
                Behavior on opacity { NumberAnimation { duration: Ui.normal } }
            }
        }

        TextEdit {
            id: edit
            // as wide as the widest line, so diff line colours reach the edge when scrolled
            width: block.wrap ? view.width : Math.max(view.width, implicitWidth)
            topPadding: 10
            bottomPadding: 12
            leftPadding: 14
            rightPadding: 14
            textFormat: TextEdit.RichText // the highlighter's colours; no links, no images
            // Filled in from C++ with a copy of the highlighted document (no `text`, no HTML):
            // again when the theme changes (revision); a folded block lays out only what
            // shows; a block still streaming is highlighted on every update, not cached.
            readonly property int filled: (markdown.revision, markdown.fillCode(textDocument, block.code, block.lang, block.folded ? block.fold : 0, !block.growing))
            color: Ui.text
            font.family: Ui.mono
            font.pixelSize: Ui.fontBody
            wrapMode: block.wrap ? TextEdit.WrapAnywhere : TextEdit.NoWrap
            tabStopDistance: metrics.averageCharacterWidth * 4
            readOnly: true
            selectByMouse: true
            selectionColor: Ui.selection
            selectedTextColor: Ui.strong
        }
    }

    // Sideways scrolling: only gestures that are mostly sideways (or Shift + wheel) move the
    // block; everything else goes on to the chat, so a touchpad scrolling the chat isn't
    // caught by a wide block it passes over.
    MouseArea {
        anchors.fill: view
        acceptedButtons: Qt.NoButton
        onWheel: (wheel) => {
            const pixel = wheel.pixelDelta.x !== 0 || wheel.pixelDelta.y !== 0
            let dx = pixel ? wheel.pixelDelta.x : wheel.angleDelta.x / 120 * 48
            let dy = pixel ? wheel.pixelDelta.y : wheel.angleDelta.y / 120 * 48
            if (wheel.modifiers & Qt.ShiftModifier && dx === 0) {
                dx = dy
                dy = 0
            }
            const room = view.contentWidth - view.width
            if (room <= 0 || Math.abs(dx) <= Math.abs(dy)) {
                wheel.accepted = false
                return
            }
            view.contentX = Math.max(0, Math.min(room, view.contentX - dx))
            wheel.accepted = true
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
                    text: block.expanded ? qsTr("Show less") : qsTr("Show all %1 lines").arg(block.lines)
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
