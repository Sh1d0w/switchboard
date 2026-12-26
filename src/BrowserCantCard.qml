import QtQuick
import QtQuick.Layouts
import Switchboard

// "Browser can't start here": a chat of a project whose browser is on, placed on a machine that
// can't run one (switchboard-core: docs/site/reference/client-contract.md, "Agents' browser":
// capability.browser `none` with its reason; a machine on an older Switchboard has no `browser`
// key). The chat has no browser there: its tools answer the machine's reason, and agents get no
// second browser in the container. The card says why, what isn't available in this chat and
// what still works, and the way to fix it (Settings → Docker & devices); closed, it stays closed
// for that machine until the app restarts. The server sends nothing for it: it is drawn from the
// machine's capability and the project's switch.
Item {
    id: card
    objectName: "browserCantCard"
    property var thread: backend.thread
    property real columnWidth: 760
    property bool lean: false     // the coordinator, a consult agent: no shell, no browser to miss
    readonly property string machineId: thread && thread.id ? (thread.machine_id || "local") : ""
    readonly property var machine: (backend.machines, backend.machines.find(m => m.id === machineId) || null)
    // a server with the browser: some machine says whether it can run one
    readonly property bool supported: (backend.machines, backend.machines.some(m => !!(m.capability && m.capability.browser)))
    readonly property var cap: machine ? Res.capOf(machine.capability, "browser") : ({})
    readonly property bool older: !!machine && !(machine.capability && machine.capability.browser)
    readonly property bool cant: supported && !!machine && (older || cap.tier === "none")
    readonly property bool shown: cant && !lean && backend.project.browser === "on" && !Res.browserCantClosed[machineId]
                                  && ["done", "archived"].indexOf(thread.status || "") < 0
    readonly property string why: older ? Res.browserUpdateLine : (cap.reason || qsTr("it can't run one"))

    height: shown ? box.height + 16 : 0
    visible: shown
    clip: true

    Rectangle {
        id: box
        x: (card.width - width) / 2
        y: 4
        width: Math.min(card.columnWidth, card.width - 48)
        height: col.implicitHeight + 28
        radius: Ui.cardCorner
        color: Ui.surface
        border.color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.45)
        ColumnLayout {
            id: col
            x: 18; y: 14
            width: box.width - 36
            spacing: 8
            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                Icon { name: "app-window"; size: 15; color: Ui.warn }
                Text {
                    objectName: "browserCantTitle"
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: qsTr("Browser can't start here")
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody
                    font.weight: Font.DemiBold
                }
                IconButton {
                    objectName: "browserCantClose"
                    icon: "x"
                    tip: qsTr("Hide for this machine")
                    onClicked: { const c = Object.assign({}, Res.browserCantClosed); c[card.machineId] = true; Res.browserCantClosed = c }
                }
            }
            Text {
                objectName: "browserCantWhy"
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: card.older ? qsTr("%1 runs an older Switchboard: %2.").arg(card.machine ? (card.machine.name || card.machineId) : "").arg(Res.browserUpdateLine.charAt(0).toLowerCase() + Res.browserUpdateLine.slice(1))
                                 : qsTr("%1 can't run a browser: %2.").arg(card.machine ? (card.machine.name || card.machineId) : "").arg(String(card.why).replace(/\.+$/, ""))
                color: Ui.text
                font.pixelSize: Ui.fontBody
            }
            Text {
                objectName: "browserCantWhat"
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: qsTr("Screenshots and recordings of web pages and browser tests need it and aren't available in this chat. Graphics, motion videos and HTML to PDF still work.")
                      + " " + (card.older ? qsTr("Update the machine in Settings → Machines.") : qsTr("Fix it in Settings → Docker & devices → Browser."))
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
            }
            PrimaryButton {
                objectName: "browserCantSettings"
                quiet: true
                implicitHeight: 28
                text: qsTr("Open Settings")
                trailingIcon: "arrow-right"
                onClicked: backend.openSettings(card.older ? 4 : 10)
            }
        }
    }
}
