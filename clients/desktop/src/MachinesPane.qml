import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Settings → Machines: the computers chats run on. Each new chat starts on the online
// machine with its project's labels that has the most room (CPU, memory, disk, chats; where
// its image is built already; cheaper ones on a tie), and stays there. Adding one gives an
// install command for it; removing one lets its running chats finish first.
ColumnLayout {
    id: pane
    spacing: 10
    property var added: null     // the machine just added: its token is shown once
    property string err: ""
    property string editing: ""  // the machine whose labels, capacity and price are open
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
    // a price per hour as typed: "0.12", "1.5", "3" (0: nothing extra, shown empty)
    function priceText(p) { return p > 0 ? String(Math.round(p * 10000) / 10000) : "" }
    Component.onCompleted: backend.loadMachines()

    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        text: qsTr("Chats run in Docker on these machines. A new chat goes to the one with the most room (CPU, memory, disk and chats) among those that run chats, are online and have the labels its project asks for, preferring one that already has its image, then the cheaper one; it stays there. Turn Runs chats off on the server itself to keep its CPU and memory for itself.")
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
                            IconButton { // its live usage
                                Layout.preferredWidth: 22
                                Layout.preferredHeight: 22
                                Layout.leftMargin: -4
                                icon: "activity"
                                iconSize: 14
                                tint: Ui.muted
                                tip: qsTr("CPU, memory and disks")
                                onClicked: usageSheet.show(row.m)
                            }
                            Chip {
                                visible: !row.m.online || row.m.state === "draining"
                                text: !row.m.online ? qsTr("offline") : row.m.removing ? qsTr("removing when idle") : qsTr("no new chats")
                                tint: !row.m.online ? Ui.bad : Ui.warn
                            }
                            Repeater {
                                model: row.m.labels || []
                                Chip { required property string modelData; text: modelData; tint: Ui.accent }
                            }
                            Item { Layout.fillWidth: true } // lets this column take the row's free space
                        }
                        RowLayout {
                            spacing: 10
                            Text { text: pane.detail(row.m); color: Ui.muted; font.pixelSize: Ui.fontSmall; visible: text !== ""; textFormat: Text.PlainText }
                            Row { // what it costs, when set
                                visible: (row.m.price || 0) > 0
                                spacing: 4
                                Icon { name: "coins"; size: 12; color: Ui.muted; anchors.verticalCenter: parent.verticalCenter }
                                Text { textFormat: Text.PlainText; text: qsTr("%1 an hour").arg(pane.priceText(row.m.price)); color: Ui.muted; font.pixelSize: Ui.fontSmall; anchors.verticalCenter: parent.verticalCenter }
                                HoverHandler { id: priceHover }
                                ToolTip.visible: priceHover.hovered
                                ToolTip.delay: 500
                                ToolTip.text: qsTr("Between machines with as much room, new chats go to the cheaper one")
                            }
                        }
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
                    RowLayout {
                    Layout.fillWidth: false
                    layoutDirection: Qt.RightToLeft
                    spacing: 6
                    Switch { // off: no new chats start here; the ones running finish here
                        visible: !row.m.removing
                        Layout.preferredWidth: 140 // the same place on every row
                        text: qsTr("Runs chats")
                        font.pixelSize: Ui.fontSmall + 1
                        checked: row.m.state === "active"
                        onToggled: pane.patch(row.m.id, { state: checked ? "active" : "draining" })
                        ToolTip.visible: hovered
                        ToolTip.delay: 500
                        ToolTip.text: checked ? qsTr("New chats can start here") : qsTr("No new chats start here; running ones finish here, then move elsewhere when they next start")
                    }
                    ConfirmButton {
                        flat: true
                        visible: !row.m.removing
                        // the server itself can't be removed: the space stays, so the rows line up
                        opacity: row.m.id !== "local" ? 1 : 0
                        enabled: row.m.id !== "local"
                        text: qsTr("Remove")
                        confirmText: row.m.running > 0 ? qsTr("Remove after its chats?") : qsTr("Remove?")
                        onConfirmed: backend.request("DELETE", "/machines/" + row.m.id, null, (e) => { pane.err = e || ""; backend.loadMachines() })
                    }
                    ConfirmButton {
                        flat: true // its chats stop now; their committed work is safe here
                        visible: row.m.removing
                        text: qsTr("Remove now")
                        confirmText: qsTr("Stop its chats?")
                        onConfirmed: backend.request("DELETE", "/machines/" + row.m.id + "?force=1", null, (e) => { pane.err = e || ""; backend.loadMachines() })
                    }
                    PrimaryButton {
                        visible: row.m.removing
                        quiet: true
                        flat: true
                        text: qsTr("Keep")
                        onClicked: pane.patch(row.m.id, { state: "active" })
                    }
                    PrimaryButton {
                        quiet: true
                        flat: true
                        text: row.open ? qsTr("Close") : qsTr("Edit")
                        onClicked: {
                            if (row.open) { pane.editing = ""; return }
                            pane.edit = { labels: (row.m.labels || []).join(", "), capacity: String(row.m.capacity), price: pane.priceText(row.m.price || 0) }
                            pane.editing = row.m.id
                        }
                    }
                    }
                }
                RowLayout { // labels, capacity and price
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
                    Icon { Layout.leftMargin: 6; name: "coins"; size: 14; color: Ui.muted }
                    Field {
                        id: price
                        Layout.preferredWidth: 84
                        horizontalAlignment: TextInput.AlignHCenter
                        placeholderText: qsTr("Free")
                        text: row.open ? pane.edit.price : ""
                        onTextEdited: pane.edit.price = text
                        // a dot or a comma, up to four decimals; empty: costs nothing extra
                        validator: RegularExpressionValidator { regularExpression: /^\d{0,5}([.,]\d{0,4})?$/ }
                        ToolTip.visible: hovered
                        ToolTip.delay: 500
                        ToolTip.text: qsTr("What it costs per hour, in any currency (the same for every machine). Leave it empty if it costs nothing extra. Between machines with as much room, new chats go to the cheaper one.")
                    }
                    Text { textFormat: Text.PlainText; text: qsTr("an hour"); color: Ui.muted; font.pixelSize: Ui.fontSmall + 1 }
                    PrimaryButton {
                        text: qsTr("Save")
                        enabled: cap.acceptableInput && price.acceptableInput
                        onClicked: {
                            pane.patch(row.m.id, { labels: lbl.text.split(",").map(s => s.trim()).filter(s => s), capacity: parseInt(cap.text),
                                                   price: parseFloat(price.text.replace(",", ".")) || 0 })
                            pane.editing = ""
                        }
                    }
                }
            }
        }
    }

    // ---- add a machine: set up over SSH (or by hand) ----
    FieldLabel { visible: !pane.added && !pane.settingUp; text: qsTr("Add a machine") }
    ColumnLayout {
        visible: !pane.added && !pane.settingUp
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
                    IconButton { icon: "copy"; tip: qsTr("Copy"); onClicked: { clip.text = modelData[1]; clip.selectAll(); clip.copy() } }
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
    MachineUsage { id: usageSheet }
    Text { textFormat: Text.PlainText; visible: pane.err !== ""; text: pane.err; color: Ui.bad; font.pixelSize: Ui.fontSmall; Layout.fillWidth: true; wrapMode: Text.Wrap }
}
