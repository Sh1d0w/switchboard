import QtQuick
import QtQuick.Controls

// One table of an answer: an outlined box (the theme's corner radius, at least 8) as wide as the table
// needs, a tinted header row, thin lines between rows and a faint highlight on the row under
// the pointer. Columns are sized in C++ (markdown.fillTable): as wide as their text when the
// table fits; long text wraps otherwise; a table too wide for the chat scrolls sideways
// rather than squashing its columns. The text is one TextEdit, so it selects and copies
// across cells as before; links open as in prose.
//   TableBlock { width: 640; md: "| a | b |\n|---|--:|\n| x | 1 |" }
Item {
    id: block
    property string md: ""
    property bool keep: true // (false while the table is still being written: not cached)
    property int fontSize: Ui.fontBody
    property bool noLinks: false // Operator's: no link leads out (RichMessage.noLinks)

    // the filled table's layout: {width, rows: [each row's top, then its bottom], end}
    readonly property real tableWidth: (edit.filled, markdown.tableLayout(edit.textDocument).width || 0)
    readonly property var layout: (edit.filled, edit.width, edit.contentHeight, markdown.tableLayout(edit.textDocument))
    readonly property var rows: layout.rows || []
    readonly property real tableTop: rows.length > 0 ? rows[0] : 0
    readonly property real tableHeight: rows.length > 1 ? rows[rows.length - 1] - tableTop : 0
    readonly property bool scrolls: tableWidth > view.width + 1
    // where the streaming caret goes, in block coordinates: after the last cell's text
    readonly property rect caret: {
        const r = (edit.filled, edit.width, edit.contentHeight, edit.positionToRectangle(layout.end || 0))
        return Qt.rect(view.x + r.x - view.contentX, view.y + r.y - tableTop, r.width, r.height)
    }

    implicitHeight: frame.height

    readonly property color lineColor: Qt.rgba(Ui.lineBase.r, Ui.lineBase.g, Ui.lineBase.b, 0.28)

    Rectangle {
        id: frame
        width: Math.min(block.width, block.tableWidth + 2)
        height: view.height + 2
        radius: Ui.blockRadius
        color: "transparent"
        border.color: Qt.rgba(Ui.lineBase.r, Ui.lineBase.g, Ui.lineBase.b, 0.45)

        // the header row's band (its top corners follow the box's)
        Rectangle {
            x: 1
            y: 1
            width: frame.width - 2
            height: block.rows.length > 1 ? block.rows[1] - block.tableTop : 0
            topLeftRadius: Math.max(0, frame.radius - 1)
            topRightRadius: Math.max(0, frame.radius - 1)
            color: Qt.rgba(Ui.lineBase.r, Ui.lineBase.g, Ui.lineBase.b, 0.16)
        }
        // the row under the pointer (not the header)
        Rectangle {
            objectName: "tableRowHover"
            readonly property int row: {
                if (!hover.hovered) return -1
                const y = hover.point.position.y - 1 + block.tableTop
                for (let i = 1; i < block.rows.length - 1; ++i)
                    if (y >= block.rows[i] && y < block.rows[i + 1]) return i
                return -1
            }
            readonly property bool last: row === block.rows.length - 2 && !block.scrolls
            visible: row > 0
            x: 1
            y: visible ? 1 + block.rows[row] - block.tableTop : 0
            width: frame.width - 2
            height: visible ? block.rows[row + 1] - block.rows[row] : 0
            bottomLeftRadius: last ? Math.max(0, frame.radius - 1) : 0
            bottomRightRadius: last ? Math.max(0, frame.radius - 1) : 0
            color: Qt.rgba(Ui.lineBase.r, Ui.lineBase.g, Ui.lineBase.b, 0.09)
        }
        // lines between rows; the one under the header a little stronger
        Repeater {
            model: Math.max(0, block.rows.length - 2)
            Rectangle {
                required property int index
                x: 1
                y: 1 + block.rows[index + 1] - block.tableTop - (index === 0 ? 1 : 0)
                width: frame.width - 2
                height: 1
                color: index === 0 ? Qt.rgba(Ui.lineBase.r, Ui.lineBase.g, Ui.lineBase.b, 0.5) : block.lineColor
            }
        }

        HoverHandler { id: hover }

        Flickable {
            id: view
            x: 1
            y: 1
            width: frame.width - 2
            // (and room under the last row for the scroll bar, when there is one)
            height: block.tableHeight + (block.scrolls ? 8 : 0)
            contentWidth: edit.width
            contentHeight: height
            flickableDirection: Flickable.HorizontalFlick
            boundsBehavior: Flickable.StopAtBounds
            // scrolled by the wheel handler below and the scroll bar; a drag selects text
            interactive: false
            clip: true
            // a slim thumb, faint while idle so a wide table shows it scrolls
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
                y: -block.tableTop // (the document has an empty line before its table)
                width: Math.max(1, block.tableWidth)
                // Filled in from C++ with a copy of the table's document (kept there), its
                // columns sized for the chat's width: again when the theme (revision), the
                // markdown, the size or the width changes (in steps of 8 px, so dragging the
                // pane's edge doesn't fill the cache with a table per pixel).
                readonly property int filled: (markdown.revision, markdown.fillTable(textDocument, block.md, block.fontSize, Math.max(0, Math.floor((block.width - 2) / 8) * 8), block.keep, block.noLinks))
                textFormat: TextEdit.RichText
                color: Ui.text
                font.pixelSize: block.fontSize
                wrapMode: TextEdit.Wrap
                readOnly: true
                selectByMouse: true
                selectionColor: Ui.selection
                onLinkActivated: (link) => block.noLinks ? backend.openInAppLink(link) : backend.openLink(link)
                LinkCursor {}
            }
        }

        // Sideways scrolling, as in code blocks: only gestures that are mostly sideways (or
        // Shift + wheel) move the table; everything else goes on to the chat.
        MouseArea {
            anchors.fill: view
            acceptedButtons: Qt.NoButton
            enabled: block.scrolls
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
    }
}
