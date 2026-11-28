import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Settings: model providers, and Git connections (GitHub App, GitLab token).
Sheet {
    id: dlg
    title: qsTr("Settings")
    property int tab: 0
    property string testing: ""
    property string err: ""
    property bool busy: false
    function openTab(i) { tab = i; err = ""; backend.loadConnections(); open() }
    width: Math.min(680, (parent ? parent.width : 800) - 60)

    // tabs
    Row {
        spacing: 4
        Layout.bottomMargin: 6
        Repeater {
            model: [qsTr("Models"), qsTr("Git connections")]
            delegate: Rectangle {
                required property int index
                required property string modelData
                width: tl.implicitWidth + 28; height: 32
                radius: 16
                color: dlg.tab === index ? Ui.accentSoft : tHover.hovered ? Ui.selection : "transparent"
                border.color: dlg.tab === index ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.5) : Ui.line
                Behavior on color { ColorAnimation { duration: Ui.fast } }
                Text { id: tl; anchors.centerIn: parent; text: modelData; color: dlg.tab === index ? Ui.accent : Ui.text; font.pixelSize: Ui.fontBody }
                HoverHandler { id: tHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: { dlg.tab = index; dlg.err = "" } }
            }
        }
    }

    // ===== Models =====
    Text {
        visible: dlg.tab === 0
        Layout.fillWidth: true
        text: qsTr("Any OpenAI-compatible endpoint: your RTX 5090 box, a local server, or a hosted API. Keys stay on the Switchboard machine and never enter agent containers.")
        color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
    }
    Repeater {
        model: dlg.tab === 0 ? backend.providers : []
        delegate: Rectangle {
            id: card
            required property var modelData
            Layout.fillWidth: true
            implicitHeight: pcol.implicitHeight + 24
            radius: Math.max(Ui.radius, 10)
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
    FieldLabel { visible: dlg.tab === 0; text: qsTr("ADD A PROVIDER") }
    RowLayout {
        visible: dlg.tab === 0
        Layout.fillWidth: true
        spacing: 8
        TextField { id: pname; Layout.preferredWidth: 140; placeholderText: qsTr("Name"); Material.roundedScale: theme.radius }
        TextField { id: purl; Layout.fillWidth: true; placeholderText: "http://rtx5090:8000/v1"; Material.roundedScale: theme.radius }
    }
    RowLayout {
        visible: dlg.tab === 0
        Layout.fillWidth: true
        spacing: 8
        TextField { id: pkey; Layout.fillWidth: true; placeholderText: qsTr("API key (optional)"); echoMode: TextInput.Password; Material.roundedScale: theme.radius }
        PrimaryButton {
            text: qsTr("Add provider")
            busy: dlg.busy
            enabled: pname.text.trim() !== "" && /^https?:\/\//.test(purl.text.trim())
            onClicked: {
                dlg.busy = true
                backend.request("POST", "/providers", { name: pname.text.trim(), base_url: purl.text.trim(), api_key: pkey.text }, (e, r) => {
                    dlg.busy = false
                    dlg.err = e || (r && r.warning) || ""
                    if (!e) { pname.text = ""; purl.text = ""; pkey.text = ""; backend.refresh() }
                })
            }
        }
    }

    // ===== Git connections =====
    GitConnections {
        visible: dlg.tab === 1
        Layout.fillWidth: true
    }

    Text { visible: dlg.err !== ""; text: dlg.err; color: Ui.bad; font.pixelSize: Ui.fontSmall; Layout.fillWidth: true; wrapMode: Text.Wrap }

    footer: [ Item { Layout.fillWidth: true }, PrimaryButton { text: qsTr("Done"); quiet: true; onClicked: dlg.close() } ]
}
