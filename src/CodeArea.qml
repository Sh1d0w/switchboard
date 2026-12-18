import QtQuick
import QtQuick.Controls

// A monospace multi-line field for scripts and variables. A plain TextEdit (not
// Material's TextArea), so nothing floats or shifts inside the box. The edit fills the
// box, so a click anywhere in it lands in the text; unwrapped lines (code) scroll sideways.
Rectangle {
    id: area
    property alias text: edit.text
    property string placeholder: ""
    property int rows: 6
    property int maxHeight: 360
    property alias readOnly: edit.readOnly
    property alias wrapMode: edit.wrapMode // NoWrap for code (scrolls sideways); Wrap for prose
    property bool tabMoves: false // Tab leaves the field (a password) instead of typing a tab (code)
    implicitHeight: Math.min(Math.max(rows * 18, edit.contentHeight) + 20, maxHeight)
    radius: Ui.smallRadius
    color: Ui.sidebar
    border.color: edit.activeFocus ? Ui.accent : Ui.line
    Behavior on border.color { ColorAnimation { duration: Ui.fast } }
    Flickable {
        id: flick
        anchors.fill: parent
        anchors.margins: 10
        clip: true
        contentWidth: edit.width
        contentHeight: edit.height
        boundsBehavior: Flickable.StopAtBounds
        // (in the border margin, so they never cover the last line or column)
        ScrollBar.vertical: ScrollBar {
            parent: area
            x: area.width - width - 1
            y: 10
            width: 8
            height: area.height - 20
            visible: flick.contentHeight > flick.height // (else it would take the margin's clicks)
        }
        ScrollBar.horizontal: ScrollBar {
            parent: area
            x: 10
            y: area.height - height - 1
            width: area.width - 20
            height: 8
            visible: flick.contentWidth > flick.width
        }
        function ensureVisible(r) {
            if (contentY >= r.y) contentY = r.y
            else if (contentY + height <= r.y + r.height) contentY = r.y + r.height - height
            if (contentX >= r.x) contentX = r.x
            else if (contentX + width <= r.x + r.width) contentX = r.x + r.width - width
            contentX = Math.max(0, Math.min(contentX, contentWidth - width))
        }
        TextEdit {
            id: edit
            width: wrapMode === TextEdit.NoWrap ? Math.max(flick.width, contentWidth + 2) : flick.width
            height: Math.max(flick.height, contentHeight)
            font.family: Ui.mono
            font.pixelSize: Ui.fontSmall + 1
            color: Ui.strong
            selectionColor: Ui.selection
            selectByMouse: true
            wrapMode: TextEdit.NoWrap
            onCursorRectangleChanged: flick.ensureVisible(cursorRectangle)
            Keys.onTabPressed: (e) => {
                if (area.tabMoves) nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
                else e.accepted = false
            }
            Keys.onBacktabPressed: (e) => {
                if (area.tabMoves) nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)
                else e.accepted = false
            }
            // (deleting text shrinks the line: keep the view within it)
            onWidthChanged: flick.contentX = Math.max(0, Math.min(flick.contentX, width - flick.width))
        }
        Text {
            width: flick.width
            textFormat: Text.PlainText
            visible: edit.text === "" && !edit.activeFocus
            text: area.placeholder
            color: Ui.muted
            font: edit.font
        }
    }
    // the border margin, outside the text: the cursor goes to the nearest place in the text
    TapHandler {
        onTapped: (point) => {
            const p = edit.mapFromItem(area, point.position)
            if (!edit.readOnly && (p.x < 0 || p.y < 0 || p.x > edit.width || p.y > edit.height))
                edit.cursorPosition = edit.positionAt(Math.max(0, Math.min(p.x, edit.width)),
                                                      Math.max(0, Math.min(p.y, edit.height)))
            edit.forceActiveFocus()
        }
    }
}
