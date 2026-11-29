import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Switch the chat's model: filter, arrow keys, Enter. Grouped by provider, with
// what each model can do.
Popup {
    id: picker
    anchors.centerIn: Overlay.overlay
    width: 460
    height: Math.min(520, list.contentHeight + 150)
    modal: true
    padding: 0
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45); Behavior on opacity { NumberAnimation { duration: Ui.normal } } }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
        NumberAnimation { property: "scale"; from: 0.96; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
    background: Rectangle { color: Ui.raised; radius: Math.max(Ui.radius, 8); border.color: Ui.line }

    readonly property string current: backend.thread.model_id || ""
    readonly property var rows: backend.models
        .filter(m => (m.provider_id + " " + m.name + " " + backend.modelLabel(m.id)).toLowerCase().includes(filter.text.toLowerCase()))
        .map(m => Object.assign({ group: (backend.providers, backend.modelLabel(m.id).split(" · ")[0]) }, m))

    onOpened: { filter.text = ""; filter.forceActiveFocus(); list.currentIndex = Math.max(0, rows.findIndex(r => r.id === current)) }

    contentItem: ColumnLayout {
        spacing: 0
        Field {
            id: filter
            Layout.fillWidth: true
            Layout.margins: 14
            placeholderText: qsTr("Switch model for this chat")
            Keys.onDownPressed: list.incrementCurrentIndex()
            Keys.onUpPressed: list.decrementCurrentIndex()
            onAccepted: picker.choose(list.currentIndex)
        }
        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: picker.rows
            highlightMoveDuration: Ui.fast
            highlight: Rectangle { color: Ui.selection; radius: Ui.smallRadius }
            section.property: "group"
            section.delegate: Text {
                textFormat: Text.PlainText
                required property string section
                text: section.toUpperCase()
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
                font.letterSpacing: 1.1
                leftPadding: 18; topPadding: 10; bottomPadding: 4
            }
            delegate: Item {
                required property var modelData
                required property int index
                width: list.width
                height: 40
                readonly property bool usable: modelData.caps.tools !== false
                opacity: usable ? 1 : 0.45
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 18
                    anchors.rightMargin: 18
                    spacing: 6
                    Item { Layout.preferredWidth: 16; Layout.preferredHeight: 16; Icon { anchors.centerIn: parent; visible: modelData.id === picker.current; name: "check"; size: 16; color: Ui.accent } }
                    Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: modelData.name; color: Ui.strong; font.pixelSize: Ui.fontBody; elide: Text.ElideRight }
                    Chip { visible: modelData.caps.tools === true; text: qsTr("tools") }
                    Chip { visible: modelData.caps.tools === false; text: qsTr("chat only"); tint: Ui.warn }
                    Chip { visible: modelData.caps.vision === true; text: qsTr("vision") }
                    Chip { visible: modelData.caps.reasoning === true; text: qsTr("reasoning") }
                    Chip { visible: (modelData.caps.context || 0) > 0; text: modelData.caps.context >= 1000000 ? (modelData.caps.context / 1048576).toFixed(0) + "M" : Math.round(modelData.caps.context / 1024) + "k" }
                }
                HoverHandler { cursorShape: Qt.PointingHandCursor; onHoveredChanged: if (hovered) list.currentIndex = index }
                TapHandler { onTapped: picker.choose(index) }
            }
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.margins: 14
            text: qsTr("Switching writes a handoff summary and starts a new session on the new model. Files and branch stay as they are.")
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
            wrapMode: Text.Wrap
        }
    }

    function choose(i) {
        const r = rows[i]
        if (!r) return
        if (r.id !== current) backend.setModel(r.id)
        close()
    }
}
