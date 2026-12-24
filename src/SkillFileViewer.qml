import QtQuick
import QtQuick.Controls

// One of a skill's text files, read-only, in a window over the app: from the server (path:
// a request path) or given (text).
ModalFrame {
    id: fv
    objectName: "skillFileViewer"
    property string file: ""
    property string text: ""
    property string err: ""
    property bool loading: false
    readonly property bool long: { const lines = text.split("\n"); return lines.length > 60 || lines.some(l => l.length > 78) }
    size: long ? "large" : "medium"
    title: file.slice(file.lastIndexOf("/") + 1)
    note: file.slice(0, Math.max(0, file.lastIndexOf("/")))
    mono: true
    headerActions: CopyButton { visible: fv.text !== ""; implicitWidth: 32; implicitHeight: 32; text: fv.text }

    // a file from the server, as text
    property int req: 0 // (a reply for an earlier file is dropped)
    function showFrom(path, name) {
        const r = ++req
        file = name; text = ""; err = ""; loading = true
        open()
        backend.requestText(path, (e, body) => {
            if (r !== fv.req) return
            loading = false
            if (e) err = e; else text = body
        })
    }
    function showText(name, body) { ++req; file = name; text = body; err = ""; loading = false; open() }

    fillHeight: fileText.implicitHeight
    scroller: readView.contentItem
    fill: ScrollView {
        id: readView
        anchors.fill: parent
        contentWidth: availableWidth
        TextEdit {
            id: fileText
            objectName: "skillFileText"
            width: readView.availableWidth // (not the parent's: see MemoryViewer.qml's text)
            padding: 20
            textFormat: TextEdit.PlainText // (a skill's file: never markup)
            text: fv.loading ? qsTr("Loading…") : fv.err !== "" ? fv.err : fv.text
            color: fv.err !== "" ? Ui.bad : Ui.text
            font.family: Ui.mono
            font.pixelSize: Ui.fontBody
            wrapMode: TextEdit.Wrap
            readOnly: true
            selectByMouse: true
            selectionColor: Ui.selection
        }
    }
}
