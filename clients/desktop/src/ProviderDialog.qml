import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Model providers: any OpenAI-compatible endpoint (URL + optional key), its models,
// and a capability test that checks tool calling and vision for real.
Sheet {
    id: dlg
    title: qsTr("Model providers")
    subtitle: qsTr("Any OpenAI-compatible endpoint: your RTX 5090 box, a local server, or a hosted API. Keys stay on the Switchboard machine and never enter agent containers.")
    property string testing: ""
    property string err: ""

    Repeater {
        model: backend.providers
        delegate: Rectangle {
            id: card
            required property var modelData
            Layout.fillWidth: true
            implicitHeight: pcol.implicitHeight + 24
            radius: Ui.radius
            color: Ui.surface
            border.color: Ui.line
            ColumnLayout {
                id: pcol
                x: 14; y: 12
                width: parent.width - 28
                spacing: 6
                RowLayout {
                    Layout.fillWidth: true
                    Text { text: card.modelData.name; color: Ui.strong; font.pixelSize: Ui.fontBody + 1; font.weight: Font.DemiBold }
                    Text { Layout.fillWidth: true; text: card.modelData.base_url; color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono; elide: Text.ElideMiddle }
                    Chip { text: card.modelData.has_key ? qsTr("key set") : qsTr("no key") }
                    IconButton { glyph: "↻"; tip: qsTr("Refresh models"); onClicked: backend.request("POST", "/providers/" + card.modelData.id + "/refresh", null, () => backend.refresh()) }
                    IconButton { glyph: "✕"; tip: qsTr("Remove"); tint: Ui.bad; onClicked: backend.request("DELETE", "/providers/" + card.modelData.id, null, () => backend.refresh()) }
                }
                Repeater {
                    model: backend.models.filter(m => m.provider_id === card.modelData.id)
                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 6
                        Text { Layout.fillWidth: true; text: modelData.name; color: Ui.text; font.pixelSize: Ui.fontBody; elide: Text.ElideRight }
                        Chip { visible: modelData.caps.tools !== undefined; text: modelData.caps.tools ? qsTr("tools ✓") : qsTr("tools ✕"); tint: modelData.caps.tools ? Ui.ok : Ui.warn }
                        Chip { visible: modelData.caps.vision !== undefined; text: modelData.caps.vision ? qsTr("vision ✓") : qsTr("vision ✕"); tint: modelData.caps.vision ? Ui.ok : Ui.muted }
                        Chip { visible: modelData.caps.reasoning === true; text: qsTr("reasoning") }
                        PrimaryButton {
                            text: modelData.tested ? qsTr("Re-test") : qsTr("Test")
                            quiet: true
                            implicitHeight: 26
                            busy: dlg.testing === modelData.id
                            onClicked: {
                                dlg.testing = modelData.id
                                backend.request("POST", "/models/test", { id: modelData.id }, (e) => { dlg.testing = ""; dlg.err = e || ""; backend.refresh() })
                            }
                        }
                    }
                }
            }
        }
    }

    FieldLabel { text: qsTr("ADD A PROVIDER") }
    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        TextField { id: name; Layout.preferredWidth: 140; placeholderText: qsTr("Name"); Material.roundedScale: theme.radius }
        TextField { id: url; Layout.fillWidth: true; placeholderText: "http://rtx5090:8000/v1"; Material.roundedScale: theme.radius }
    }
    TextField { id: key; Layout.fillWidth: true; placeholderText: qsTr("API key (optional)"); echoMode: TextInput.Password; Material.roundedScale: theme.radius }
    Text { visible: dlg.err !== ""; text: dlg.err; color: Ui.bad; font.pixelSize: Ui.fontSmall; Layout.fillWidth: true; wrapMode: Text.Wrap }

    footer: [
        Item { Layout.fillWidth: true },
        PrimaryButton { text: qsTr("Close"); quiet: true; onClicked: dlg.close() },
        PrimaryButton {
            id: addBtn
            text: qsTr("Add provider")
            enabled: name.text.trim() !== "" && /^https?:\/\//.test(url.text.trim())
            onClicked: {
                addBtn.busy = true
                backend.request("POST", "/providers", { name: name.text.trim(), base_url: url.text.trim(), api_key: key.text }, (e, r) => {
                    addBtn.busy = false
                    dlg.err = e || (r && r.warning) || ""
                    if (!e) { name.text = ""; url.text = ""; key.text = ""; backend.refresh() }
                })
            }
        }
    ]
}
