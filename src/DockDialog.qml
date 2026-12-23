import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One of the chat dock's views, large over the window (Pull requests, Memory, Skills): a
// header with its icon, title and close button over the content. Opened from its dock pill or
// shortcut; closes on Esc, a click outside or the button, unless holdOpen (an edit in progress).
//   DockDialog { title: qsTr("Memory"); icon: "book-open"; MemoryView { … } }
Popup {
    id: dd
    property string title: ""
    property string icon: ""
    property string subtitle: ""
    property string help: "" // the longer story, behind a help icon beside the title
    property bool holdOpen: false
    property bool bare: false // the content has its own header (a request opened in full)
    property real maxWidth: 1100
    default property alias content: body.data
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(maxWidth, (parent ? parent.width : 1200) - 80)
    height: (parent ? parent.height : 800) - 80
    modal: true
    focus: true // (Esc reaches it at once)
    padding: 0
    closePolicy: holdOpen ? Popup.NoAutoClose : Popup.CloseOnEscape | Popup.CloseOnPressOutside
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.55) }
    background: Rectangle { color: Ui.sidebar; radius: Ui.radius; border.color: Ui.line }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
        NumberAnimation { property: "scale"; from: 0.98; to: 1; duration: Ui.slow; easing.type: Easing.OutCubic }
    }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Ui.fast } }

    contentItem: ColumnLayout {
        spacing: 0
        RowLayout {
            visible: !dd.bare
            Layout.fillWidth: true
            Layout.preferredHeight: 52
            Layout.leftMargin: 18
            Layout.rightMargin: 10
            spacing: 9
            Icon { name: dd.icon; size: 16; color: Ui.muted; visible: dd.icon !== "" }
            Text {
                objectName: "dockDialogTitle"
                textFormat: Text.PlainText
                text: dd.title
                color: Ui.strong
                font.pixelSize: Ui.fontBody + 1
                font.weight: Font.DemiBold
            }
            InfoTip { objectName: "dockDialogHelp"; visible: dd.help !== ""; text: dd.help }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: dd.subtitle
                color: Ui.muted
                font.pixelSize: Ui.fontSmall + 1
                elide: Text.ElideRight
            }
            CloseButton { objectName: "dockDialogClose"; enabled: !dd.holdOpen; onClicked: dd.close() }
        }
        Rectangle { visible: !dd.bare; Layout.fillWidth: true; Layout.preferredHeight: 1; color: Ui.line }
        Item {
            id: body
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
        }
    }
}
