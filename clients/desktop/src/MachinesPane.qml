import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Settings → Machines: the computers chats run on. Each chat starts on the least busy
// online machine that has its project's labels, and stays there. Adding one gives an
// install command for it; removing one lets its running chats finish first.
ColumnLayout {
    id: pane
    spacing: 10
    property bool owner: false
    property var added: null     // the machine just added: its token is shown once
    property string err: ""
    property string editing: ""  // the machine whose labels and capacity are open
    property var edit: ({})
    // a machine being set up over SSH
    property var setupMachine: null
    property string setupName: ""
    property string setupTarget: ""
    readonly property bool settingUp: setupMachine !== null && hostSetup.state !== "idle"

    function create(then) {
        backend.request("POST", "/machines", { name: mname.text.trim(), labels: mlabels.text.split(",").map(s => s.trim()).filter(s => s) }, (e, r) => {
            pane.err = e || ""
            if (e) return
            mname.text = ""; mlabels.text = ""
            backend.loadMachines()
            then(r)
        })
    }
    function setUp() {
        setupName = mname.text.trim()
        setupTarget = mssh.text.trim()
        create((r) => {
            pane.setupMachine = r.machine
            mssh.text = ""
            hostSetup.setupMachine(pane.setupTarget, r.server, r.token)
        })
    }
    // gave up on a failed setup: the machine it made goes too
    function abandon() {
        hostSetup.cancel()
        if (setupMachine) backend.request("DELETE", "/machines/" + setupMachine.id + "?force=1", null, () => backend.loadMachines())
        setupMachine = null
    }

    function patch(id, body) {
        backend.request("PATCH", "/machines/" + id, body, (e) => { pane.err = e || ""; backend.loadMachines() })
    }
    function detail(m) {
        const i = m.info || {}
        const parts = []
        if (i.hostname) parts.push(i.hostname)
        if (i.cpus) parts.push(i.cpus === 1 ? qsTr("1 CPU") : qsTr("%1 CPUs").arg(i.cpus))
        if (i.memory_mb) parts.push(qsTr("%1 GB").arg(Math.round(i.memory_mb / 1024)))
        if (m.id === "local") parts.unshift(qsTr("the server itself"))
        return parts.join(" · ")
    }
    Component.onCompleted: backend.loadMachines()

    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        text: qsTr("Chats run in Docker on these machines. A new chat goes to the least busy one that's online and has the labels its project asks for, and stays there. Add machines on your tailnet when you run a lot of chats, and remove them when you don't.")
        color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
    }

    Repeater {
        model: backend.machines
        Rectangle {
            id: row
            required property var modelData
            readonly property var m: modelData
            readonly property bool open: pane.editing === m.id
            Layout.fillWidth: true
            implicitHeight: col.implicitHeight + 20
            radius: Math.max(Ui.radius, 10)
            color: Ui.surface
            border.color: Ui.line
            Column {
                id: col
                x: 14; y: 10
                width: parent.width - 28
                spacing: 8
                RowLayout {
                    width: parent.width
                    spacing: 10
                    Rectangle {
                        width: 8; height: 8; radius: 4
                        color: !row.m.online ? Ui.bad : row.m.state === "draining" ? Ui.warn : Ui.ok
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        RowLayout {
                            spacing: 8
                            Text { text: row.m.name; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold; textFormat: Text.PlainText; elide: Text.ElideRight; Layout.maximumWidth: 220 }
                            Chip {
                                visible: !row.m.online || row.m.state === "draining"
                                text: !row.m.online ? qsTr("offline") : row.m.removing ? qsTr("removing when idle") : qsTr("draining")
                                tint: !row.m.online ? Ui.bad : Ui.warn
                            }
                            Repeater {
                                model: row.m.labels || []
                                Chip { required property string modelData; text: modelData; tint: Ui.accent }
                            }
                            Item { Layout.fillWidth: true } // lets this column take the row's free space
                        }
                        Text { text: pane.detail(row.m); color: Ui.muted; font.pixelSize: Ui.fontSmall; visible: text !== ""; textFormat: Text.PlainText }
                    }
                    // load: running chats out of its capacity
                    ColumnLayout {
                        Layout.fillWidth: false // layouts fill by default
                        Layout.preferredWidth: 96
                        spacing: 3
                        Text { textFormat: Text.PlainText; Layout.alignment: Qt.AlignRight; text: qsTr("%1 of %2 chats").arg(row.m.running).arg(row.m.capacity); color: Ui.text; font.pixelSize: Ui.fontSmall }
                        Rectangle {
                            Layout.preferredWidth: 90; height: 4; radius: 2
                            color: Ui.line
                            Rectangle {
                                width: parent.width * Math.min(1, row.m.running / Math.max(1, row.m.capacity)); height: parent.height; radius: 2
                                color: row.m.running >= row.m.capacity ? Ui.warn : Ui.accent
                            }
                        }
                    }
                    Row {
                    Layout.preferredWidth: 250
                    layoutDirection: Qt.RightToLeft
                    spacing: 6
                    ConfirmButton {
                        flat: true
                        visible: pane.owner && row.m.id !== "local" && !row.m.removing
                        text: qsTr("Remove")
                        confirmText: row.m.running > 0 ? qsTr("Remove after its chats?") : qsTr("Remove?")
                        onConfirmed: backend.request("DELETE", "/machines/" + row.m.id, null, (e) => { pane.err = e || ""; backend.loadMachines() })
                    }
                    PrimaryButton {
                        visible: pane.owner && !row.m.removing
                        quiet: true
                        flat: true
                        text: row.m.state === "draining" ? qsTr("Resume") : qsTr("Drain")
                        onClicked: pane.patch(row.m.id, { state: row.m.state === "draining" ? "active" : "draining" })
                    }
                    ConfirmButton {
                        flat: true // its chats stop now; their committed work is safe here
                        visible: pane.owner && row.m.removing
                        text: qsTr("Remove now")
                        confirmText: qsTr("Stop its chats?")
                        onConfirmed: backend.request("DELETE", "/machines/" + row.m.id + "?force=1", null, (e) => { pane.err = e || ""; backend.loadMachines() })
                    }
                    PrimaryButton {
                        visible: pane.owner && row.m.removing
                        quiet: true
                        flat: true
                        text: qsTr("Keep")
                        onClicked: pane.patch(row.m.id, { state: "active" })
                    }
                    PrimaryButton {
                        visible: pane.owner
                        quiet: true
                        flat: true
                        text: row.open ? qsTr("Close") : qsTr("Edit")
                        onClicked: {
                            if (row.open) { pane.editing = ""; return }
                            pane.edit = { labels: (row.m.labels || []).join(", "), capacity: String(row.m.capacity) }
                            pane.editing = row.m.id
                        }
                    }
                    }
                }
                RowLayout { // labels and capacity
                    visible: row.open
                    width: parent.width
                    spacing: 8
                    Text { textFormat: Text.PlainText; text: qsTr("Labels"); color: Ui.muted; font.pixelSize: Ui.fontSmall + 1 }
                    Field {
                        id: lbl
                        Layout.fillWidth: true
                        placeholderText: qsTr("Labels, separated by commas")
                        text: row.open ? pane.edit.labels : ""
                        onTextEdited: pane.edit.labels = text // kept when the list refreshes
                    }
                    Text { textFormat: Text.PlainText; Layout.leftMargin: 6; text: qsTr("Chats at once"); color: Ui.muted; font.pixelSize: Ui.fontSmall + 1 }
                    Field {
                        id: cap
                        Layout.preferredWidth: 56
                        horizontalAlignment: TextInput.AlignHCenter
                        text: row.open ? pane.edit.capacity : ""
                        onTextEdited: pane.edit.capacity = text
                        validator: IntValidator { bottom: 1; top: 256 }
                    }
                    PrimaryButton {
                        text: qsTr("Save")
                        enabled: cap.acceptableInput
                        onClicked: {
                            pane.patch(row.m.id, { labels: lbl.text.split(",").map(s => s.trim()).filter(s => s), capacity: parseInt(cap.text) })
                            pane.editing = ""
                        }
                    }
                }
            }
        }
    }

    // ---- add a machine: set up over SSH (or by hand) ----
    Text {
        visible: !pane.owner
        Layout.fillWidth: true
        text: qsTr("This app can't add or remove machines on this server. Settings → Devices → Manage this server from this app sets that up.")
        textFormat: Text.PlainText
        color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
    }
    FieldLabel { visible: pane.owner && !pane.added && !pane.settingUp; text: qsTr("Add a machine") }
    ColumnLayout {
        visible: pane.owner && !pane.added && !pane.settingUp
        Layout.fillWidth: true
        spacing: 8
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Field { id: mname; Layout.fillWidth: true; placeholderText: qsTr("Machine name") }
            Field { id: mlabels; Layout.preferredWidth: 200; placeholderText: qsTr("Labels (optional)") }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Field { id: mssh; Layout.fillWidth: true; placeholderText: qsTr("Its SSH address, like user@host"); onAccepted: if (mname.text.trim() && text.trim()) pane.setUp() }
            PrimaryButton { text: qsTr("Set it up"); enabled: mname.text.trim() !== "" && mssh.text.trim() !== ""; onClicked: pane.setUp() }
        }
        RowLayout {
            spacing: 6
            Text {
                textFormat: Text.PlainText
                text: qsTr("It installs what's missing there over SSH, with your keys, and joins the pool.")
                color: Ui.muted; font.pixelSize: Ui.fontSmall
            }
            Text {
                textFormat: Text.PlainText
                text: qsTr("Install it by hand")
                color: byHand.hovered ? Ui.strong : Ui.link
                font.pixelSize: Ui.fontSmall
                HoverHandler { id: byHand; cursorShape: Qt.PointingHandCursor }
                TapHandler { enabled: mname.text.trim() !== ""; onTapped: pane.create((r) => { pane.added = r }) }
            }
        }
    }
    SetupProgress { // the setup, live
        visible: pane.settingUp
        Layout.fillWidth: true
        Layout.topMargin: 6
        title: qsTr("Adding %1").arg(pane.setupName)
        target: pane.setupTarget
        onBack: pane.abandon()
    }
    PrimaryButton {
        visible: pane.settingUp && hostSetup.state === "done"
        text: qsTr("Done")
        onClicked: { hostSetup.cancel(); pane.setupMachine = null }
    }
    Rectangle { // how to connect the new machine, shown once
        visible: pane.added !== null
        Layout.fillWidth: true
        implicitHeight: addedCol.implicitHeight + 24
        radius: Math.max(Ui.radius, 10)
        color: Ui.accentSoft
        border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.5)
        ColumnLayout {
            id: addedCol
            x: 14; y: 12
            width: parent.width - 28
            spacing: 8
            Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: qsTr("On “%1” (Linux with Docker, on your tailnet), run this and paste the token when it asks:").arg(pane.added ? pane.added.machine.name : ""); color: Ui.strong; font.pixelSize: Ui.fontBody; wrapMode: Text.Wrap }
            Repeater {
                model: pane.added ? [[qsTr("Command"), pane.added.install], [qsTr("Token"), pane.added.token]] : []
                RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    Text { textFormat: Text.PlainText; Layout.preferredWidth: 70; text: modelData[0]; color: Ui.muted; font.pixelSize: Ui.fontSmall }
                    Field { Layout.fillWidth: true; text: modelData[1]; readOnly: true; selectByMouse: true; font.family: Ui.mono; font.pixelSize: Ui.fontSmall }
                    IconButton { glyph: "⧉"; tip: qsTr("Copy"); onClicked: { clip.text = modelData[1]; clip.selectAll(); clip.copy() } }
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: pane.added && pane.added.server.indexOf("127.0.0.1") >= 0
                text: qsTr("This server only knows its local address, which other machines can't reach. Start it with PUBLIC_URL=https://<this machine>.<tailnet>.ts.net (make start) and add the machine again.")
                color: Ui.warn; font.pixelSize: Ui.fontSmall; wrapMode: Text.Wrap
            }
            Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: qsTr("The token is shown only now. The machine appears above as soon as it connects."); color: Ui.muted; font.pixelSize: Ui.fontSmall; wrapMode: Text.Wrap }
            PrimaryButton { quiet: true; text: qsTr("Done"); onClicked: pane.added = null }
        }
    }
    TextEdit { id: clip; visible: false }
    Text { textFormat: Text.PlainText; visible: pane.err !== ""; text: pane.err; color: Ui.bad; font.pixelSize: Ui.fontSmall; Layout.fillWidth: true; wrapMode: Text.Wrap }
}
