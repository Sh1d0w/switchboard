import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// A modal sheet with a title, scrollable content and a footer row.
Popup {
    id: sheet
    property string title: ""
    property string subtitle: ""
    default property alias content: body.data
    property alias footer: foot.data
    // A sheet with tabs keeps one height (its content scrolls), so switching tabs doesn't
    // make it jump; others fit their content.
    property int fixedHeight: 0
    function scrollToTop() { scroll.ScrollBar.vertical.position = 0 }
    function scrollToEnd() { scroll.ScrollBar.vertical.position = 1 - scroll.ScrollBar.vertical.size }
    // an item of the content, scrolled to the top of the view (as far as the content goes)
    function reveal(item) {
        const f = scroll.contentItem
        const y = item.mapToItem(body, 0, 0).y
        f.contentY = Math.max(0, Math.min(f.contentHeight - f.height, y - 4))
    }
    anchors.centerIn: Overlay.overlay
    width: Math.min(640, (parent ? parent.width : 800) - 60)
    height: Math.min(fixedHeight > 0 ? fixedHeight : implicitContentHeight, (parent ? parent.height : 700) - 60)
    modal: true
    focus: true // (Esc reaches it at once)
    padding: 0
    closePolicy: Popup.CloseOnEscape
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.5) }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
        NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: Ui.slow; easing.type: Easing.OutCubic }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
    background: Rectangle { color: Ui.raised; radius: Math.max(Ui.radius, 8); border.color: Ui.line }

    contentItem: ColumnLayout {
        spacing: 0
        Column {
            Layout.fillWidth: true
            Layout.margins: 22
            Layout.bottomMargin: 10
            spacing: 4
            Text { textFormat: Text.PlainText; text: sheet.title; color: Ui.strong; font.pixelSize: Ui.fontTitle; font.weight: Font.DemiBold }
            Text { textFormat: Text.PlainText; visible: text !== ""; text: sheet.subtitle; color: Ui.muted; font.pixelSize: Ui.fontBody; width: parent.width; wrapMode: Text.Wrap }
        }
        ScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: body.implicitHeight
            contentWidth: availableWidth
            clip: true
            ColumnLayout {
                id: body
                width: scroll.availableWidth - 44
                x: 22
                spacing: 12
            }
        }
        Rectangle { Layout.fillWidth: true; height: 1; color: Ui.line }
        RowLayout {
            id: foot
            Layout.fillWidth: true
            Layout.margins: 14
            spacing: 8
        }
    }
}
