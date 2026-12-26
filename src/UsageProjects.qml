import QtQuick
import QtQuick.Controls.Basic as B
import QtQuick.Layouts
import "usage.js" as Usage

// The projects of the period; one opens on its models. rows are usage.js's projects.
SettingsCard {
    id: table
    property var rows: []
    property var nameOf: (row) => row.id
    property var modelName: (row) => row.name
    property var accountName: (id) => id
    property var tokens: (n) => String(n)
    property var costText: (row) => ""
    property var colorOf: (account) => Ui.accent
    property var opened: ({})
    readonly property real longest: rows.reduce((m, r) => Math.max(m, r.tokens), 0)
    readonly property int figureWidth: 76
    padding: 0
    spacing: 0
    readonly property var keys: rows.map(r => r.id)
    onKeysChanged: Usage.sync(shown, keys)
    ListModel { id: shown }

    component Figure: Text {
        Layout.preferredWidth: table.figureWidth
        horizontalAlignment: Text.AlignRight
        textFormat: Text.PlainText
        color: Ui.text
        font.pixelSize: Ui.fontBody
    }
    RowLayout {
        Layout.fillWidth: true
        Layout.margins: 16
        Layout.topMargin: 12; Layout.bottomMargin: 10
        spacing: 8
        Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: qsTr("By project"); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
        Figure { text: qsTr("Tokens"); font.pixelSize: Ui.fontSmall }
        Figure { text: qsTr("Requests"); font.pixelSize: Ui.fontSmall }
        Figure { text: qsTr("API cost"); font.pixelSize: Ui.fontSmall }
        Item { implicitWidth: 14 }
    }
    Repeater {
        model: shown
        ColumnLayout {
            id: project
            required property string key
            readonly property var modelData: table.rows.find(r => r.id === key) || { id: key, tokens: 0, requests: 0, cost: 0, parts: [], models: [] }
            readonly property bool open: !!table.opened[modelData.id]
            Layout.fillWidth: true
            spacing: 0
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
            B.AbstractButton {
                id: head
                objectName: "usageProject"
                Layout.fillWidth: true
                implicitHeight: 42
                leftPadding: 16; rightPadding: 16
                hoverEnabled: true
                activeFocusOnTab: true
                Accessible.name: table.nameOf(project.modelData) + ", " + table.tokens(project.modelData.tokens)
                Accessible.description: project.open ? qsTr("Hide its models") : qsTr("Show its models")
                function flip() { const o = Object.assign({}, table.opened); o[project.modelData.id] = !project.open; table.opened = o }
                onClicked: flip()
                Keys.onReturnPressed: flip()
                background: Rectangle {
                    color: head.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
                    border.color: head.visualFocus ? Ui.accent : "transparent"
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                }
                contentItem: RowLayout {
                    spacing: 8
                    Text { Layout.preferredWidth: 150; textFormat: Text.PlainText; text: table.nameOf(project.modelData); elide: Text.ElideRight; color: Ui.strong; font.pixelSize: Ui.fontBody }
                    UsageBar { Layout.fillWidth: true; parts: project.modelData.parts; of: table.longest; colorOf: table.colorOf }
                    Figure { text: table.tokens(project.modelData.tokens); color: Ui.strong; font.weight: Font.DemiBold }
                    Figure { text: project.modelData.requests.toLocaleString(Qt.locale(), 'f', 0) }
                    Figure { text: table.costText(project.modelData) }
                    Icon { name: "chevron-right"; size: 14; color: Ui.text; rotation: project.open ? 90 : 0; Behavior on rotation { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } } }
                }
            }
            Repeater {
                model: project.open ? project.modelData.models : []
                RowLayout {
                    id: line
                    required property int index
                    required property var modelData
                    objectName: "usageProjectModel"
                    Layout.fillWidth: true
                    Layout.leftMargin: 32; Layout.rightMargin: 16
                    Layout.topMargin: index === 0 ? 8 : 0
                    Layout.bottomMargin: 10
                    spacing: 8
                    Rectangle { implicitWidth: 8; implicitHeight: 8; radius: height / 2; color: table.colorOf(line.modelData.account) }
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: table.modelName(line.modelData) + "  ·  " + table.accountName(line.modelData.account)
                        elide: Text.ElideRight; color: Ui.text; font.pixelSize: Ui.fontBody
                    }
                    Figure { text: table.tokens(line.modelData.tokens) }
                    Figure { text: line.modelData.requests.toLocaleString(Qt.locale(), 'f', 0) }
                    Figure { text: table.costText(line.modelData) }
                    Item { implicitWidth: 14 }
                }
            }
        }
    }
}
