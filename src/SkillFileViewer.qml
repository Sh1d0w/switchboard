import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One of a skill's text files, read-only, in a window over the app: from the server (path:
// a request path) or given (text).
Popup {
    id: fv
    objectName: "skillFileViewer"
    property string title: ""
    property string text: ""
    property string err: ""
    property bool loading: false
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(parent ? parent.width - 80 : 800, 860)
    height: Math.min(parent ? parent.height - 80 : 600, 720)
    modal: true
    focus: true
    padding: 0
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    background: Rectangle { radius: Math.max(Ui.radius, 12); color: Ui.raised; border.color: Ui.line }

    // a file from the server, as text
    property int req: 0 // (a reply for an earlier file is dropped)
    function showFrom(path, name) {
        const r = ++req
        title = name; text = ""; err = ""; loading = true
        open()
        backend.requestText(path, (e, body) => {
            if (r !== fv.req) return
            loading = false
            if (e) err = e; else text = body
        })
    }
    function showText(name, body) { ++req; title = name; text = body; err = ""; loading = false; open() }

    contentItem: ColumnLayout {
        spacing: 0
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 10
            Layout.leftMargin: 16
            spacing: 8
            Icon { name: "file-text"; size: 15; color: Ui.muted }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: fv.title
                color: Ui.strong
                font.family: Ui.mono
                font.pixelSize: Ui.fontBody
                elide: Text.ElideMiddle
            }
            CopyButton { visible: fv.text !== ""; text: fv.text }
            CloseButton { onClicked: fv.close() }
        }
        Rectangle { Layout.fillWidth: true; height: 1; color: Ui.line }
        ScrollView {
            id: readView
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            TextEdit {
                objectName: "skillFileText"
                width: readView.availableWidth // (not the parent's: see MemoryViewer.qml's text)
                padding: 16
                textFormat: TextEdit.PlainText // (a skill's file: never markup)
                text: fv.loading ? qsTr("Loading…") : fv.err !== "" ? fv.err : fv.text
                color: fv.err !== "" ? Ui.bad : Ui.text
                font.family: Ui.mono
                font.pixelSize: Ui.fontSmall + 1
                wrapMode: TextEdit.Wrap
                readOnly: true
                selectByMouse: true
                selectionColor: Ui.selection
            }
        }
    }
}
