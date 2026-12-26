import QtQuick
import QtQuick.Layouts

// A line in a chat about an automation: a run started under the coordinator ("ran"), or an
// agent paused or deleted one at the user's request, with Resume / Restore. The name opens
// it in the Automations popup. Names and reasons are plain text.
Item {
    id: ev
    property string kind: "ran" // ran | paused | deleted
    property string name: ""
    property string reason: ""
    property var meta: ({})
    property real maxWidth: 600
    signal openThread(string id)
    readonly property var a: meta.automation && typeof meta.automation === "object" ? meta.automation : ({})
    readonly property string automationId: typeof meta.automation === "string" ? meta.automation : (a.id || "")
    readonly property var live: (backend.automations, backend.automation(automationId))
    property bool busy: false
    property string done: "" // "resumed" | "restored", once clicked
    implicitHeight: row.implicitHeight + 4

    RowLayout {
        id: row
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(implicitWidth, parent.width)
        spacing: 7
        Icon {
            name: ev.kind === "paused" ? "pause" : ev.kind === "deleted" ? "trash-2" : "calendar-clock"
            size: 13
            color: ev.kind === "deleted" ? Ui.bad : Ui.accentInk
        }
        Text {
            textFormat: Text.PlainText
            text: ev.kind === "paused" ? qsTr("Paused") : ev.kind === "deleted" ? qsTr("Deleted") : ""
            visible: text !== ""
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
        }
        Text { // the name: opens it
            textFormat: Text.PlainText
            text: ev.name
            color: nameHover.hovered && ev.live.id ? Ui.accentInk : Ui.text
            font.pixelSize: Ui.fontSmall
            font.weight: Font.DemiBold
            font.underline: nameHover.hovered && !!ev.live.id
            elide: Text.ElideRight
            Layout.maximumWidth: ev.maxWidth * 0.4
            HoverHandler { id: nameHover; cursorShape: ev.live.id ? Qt.PointingHandCursor : Qt.ArrowCursor }
            TapHandler { onTapped: if (ev.live.id) backend.openAutomation(ev.automationId) }
        }
        Text {
            textFormat: Text.PlainText
            text: ev.kind === "ran" ? qsTr("started") : ev.reason !== "" ? "— " + ev.reason : ""
            visible: text !== ""
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
            elide: Text.ElideRight
            Layout.maximumWidth: ev.maxWidth * 0.45
        }
        Text { // the action
            readonly property string label: ev.kind === "ran" ? (ev.meta.child ? qsTr("Open chat") : "")
                : ev.done === "resumed" ? qsTr("Resumed") : ev.done === "restored" ? qsTr("Restored, paused")
                : ev.kind === "paused" && ev.live.id && !ev.live.enabled ? qsTr("Resume")
                : ev.kind === "deleted" && !ev.live.id ? qsTr("Restore") : ""
            readonly property bool actionable: label !== "" && ev.done === "" && !ev.busy
            visible: label !== ""
            textFormat: Text.PlainText
            text: label
            color: actionable ? (actHover.hovered ? Qt.lighter(Ui.link, 1.15) : Ui.link) : Ui.muted
            font.pixelSize: Ui.fontSmall
            font.weight: Font.DemiBold
            HoverHandler { id: actHover; cursorShape: parent.actionable ? Qt.PointingHandCursor : Qt.ArrowCursor }
            TapHandler {
                enabled: parent.actionable
                onTapped: {
                    if (ev.kind === "ran") { ev.openThread(ev.meta.child); return }
                    ev.busy = true
                    if (ev.kind === "paused")
                        backend.request("PATCH", "/automations/" + ev.automationId, { enabled: true }, (err) => { ev.busy = false; if (err) backend.toast(err); else ev.done = "resumed" })
                    else
                        backend.request("POST", "/automations/restore", { definition: ev.a }, (err) => { ev.busy = false; if (err) backend.toast(err); else ev.done = "restored" })
                }
            }
        }
    }
}
