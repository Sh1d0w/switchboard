import QtQuick
import QtQuick.Controls

// A monospace multi-line field for scripts and variables. A plain TextEdit (not
// Material's TextArea), so nothing floats or shifts inside the box.
Rectangle {
    id: area
    property alias text: edit.text
    property string placeholder: ""
    property int rows: 6
    property int maxHeight: 360
    property alias readOnly: edit.readOnly
    property alias wrapMode: edit.wrapMode // NoWrap for code; Wrap for prose
    implicitHeight: Math.min(Math.max(rows, edit.lineCount) * 18 + 20, maxHeight)
    radius: Ui.smallRadius
    color: Ui.sidebar
    border.color: edit.activeFocus ? Ui.accent : Ui.line
    Behavior on border.color { ColorAnimation { duration: Ui.fast } }
    Flickable {
        id: flick
        anchors.fill: parent
        anchors.margins: 10
        clip: true
        contentWidth: Math.max(width, edit.contentWidth)
        contentHeight: edit.contentHeight
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        function ensureVisible(r) {
            if (contentY >= r.y) contentY = r.y
            else if (contentY + height <= r.y + r.height) contentY = r.y + r.height - height
        }
        TextEdit {
            id: edit
            width: flick.width
            font.family: Ui.mono
            font.pixelSize: Ui.fontSmall + 1
            color: Ui.strong
            selectionColor: Ui.selection
            selectByMouse: true
            wrapMode: TextEdit.NoWrap
            onCursorRectangleChanged: flick.ensureVisible(cursorRectangle)
        }
        Text {
            textFormat: Text.PlainText
            visible: edit.text === "" && !edit.activeFocus
            text: area.placeholder
            color: Ui.muted
            font: edit.font
        }
    }
    TapHandler { onTapped: edit.forceActiveFocus() }
}
