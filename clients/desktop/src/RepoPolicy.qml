import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Settings → Git connections → Repositories: the server's repository policy. Local
// repositories may live only in the listed folders; https:// and ssh:// repositories may be
// on public hosts, or on the user's own git servers listed here.
ColumnLayout {
    id: pane
    spacing: 10

    property var folders: []
    property var hosts: []
    property string err: ""
    property bool loaded: false // (nothing is saved before the lists are known)

    function load() {
        backend.request("GET", "/settings/repositories", null, (e, r) => {
            pane.err = e || ""
            if (e) return
            pane.folders = r.local_folders || []
            pane.hosts = r.private_hosts || []
            pane.loaded = true
        })
    }
    // change saves the list it names (the other stays); the server answers both as saved
    function save(change, done) {
        backend.request("PUT", "/settings/repositories", change, (e, r) => {
            pane.err = e || ""
            if (e) return
            pane.folders = r.local_folders || []
            pane.hosts = r.private_hosts || []
            backend.reloadProject() // (its repositories may pass now, or not)
            if (done) done()
        })
    }

    // one list: its entries with a remove button each, and a field to add one
    component PolicyList: Rectangle {
        id: list
        property string title
        property string hint
        property string empty    // shown when there are none
        property string placeholder
        property string iconName
        property var items: []
        signal added(string value, var clear)
        signal removed(int index)
        Layout.fillWidth: true
        enabled: pane.loaded
        implicitHeight: col.implicitHeight + 24
        radius: Math.max(Ui.radius, 10)
        color: Ui.surface
        border.color: Ui.line
        ColumnLayout {
            id: col
            x: 14; y: 12
            width: parent.width - 28
            spacing: 6
            Text { textFormat: Text.PlainText; text: list.title; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
            Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: list.hint; color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap }
            Text {
                visible: list.items.length === 0
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: list.empty
                color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; font.italic: true; wrapMode: Text.Wrap
            }
            Repeater {
                model: list.items
                delegate: RowLayout {
                    required property int index
                    required property string modelData
                    Layout.fillWidth: true
                    spacing: 8
                    Icon { name: list.iconName; size: 14; color: Ui.muted }
                    Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: modelData; color: Ui.text; font.family: Ui.mono; font.pixelSize: Ui.fontSmall + 1; elide: Text.ElideMiddle }
                    IconButton { icon: "x"; tip: qsTr("Remove"); hoverTint: Ui.bad; onClicked: list.removed(index) }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 4
                spacing: 8
                Field {
                    id: field
                    Layout.fillWidth: true
                    placeholderText: list.placeholder
                    font.family: Ui.mono
                    onAccepted: addBtn.clicked()
                }
                PrimaryButton {
                    id: addBtn
                    text: qsTr("Add"); icon: "plus"; quiet: true
                    enabled: field.text.trim() !== ""
                    onClicked: if (enabled) list.added(field.text.trim(), () => field.text = "")
                }
            }
        }
    }

    Text { textFormat: Text.PlainText; Layout.topMargin: 8; text: qsTr("Repositories"); color: Ui.strong; font.pixelSize: Ui.fontBody + 2; font.weight: Font.DemiBold }
    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        text: qsTr("What a project's repository address may name. Other https:// and ssh:// addresses must be on public hosts, and are cloned without this computer's SSH keys or saved passwords: private repositories come through a connection above.")
        color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
    }
    PolicyList {
        title: qsTr("Local repository folders")
        hint: qsTr("Where local repositories may live.")
        empty: qsTr("None: projects can't use repositories on the server's disk. Add the folder that holds your code, such as /home/you/code.")
        placeholder: "/home/you/code"
        iconName: "folder"
        items: pane.folders
        onAdded: (v, clear) => pane.save({ local_folders: pane.folders.concat([v]) }, clear)
        onRemoved: (i) => pane.save({ local_folders: pane.folders.filter((_, k) => k !== i) })
    }
    PolicyList {
        title: qsTr("Private git hosts")
        hint: qsTr("Your own git servers, reachable without a connection.")
        empty: qsTr("None: only public hosts.")
        placeholder: "git.example.lan, *.corp.example, 10.0.0.5"
        iconName: "server"
        items: pane.hosts
        onAdded: (v, clear) => pane.save({ private_hosts: pane.hosts.concat(v.split(/[,\s]+/).filter(s => s)) }, clear)
        onRemoved: (i) => pane.save({ private_hosts: pane.hosts.filter((_, k) => k !== i) })
    }
    Text { textFormat: Text.PlainText; visible: pane.err !== ""; text: pane.err; color: Ui.bad; font.pixelSize: Ui.fontSmall; Layout.fillWidth: true; wrapMode: Text.Wrap }
}
