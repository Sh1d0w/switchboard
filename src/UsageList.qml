import QtQuick
import QtQuick.Controls.Basic as B
import QtQuick.Layouts
import "usage.js" as Usage

// Accounts or models with their share of the tokens: each row is the filter for itself.
// rows are usage.js's: { id, tokens, parts, shown }.
SettingsCard {
    id: list
    property string title: ""
    property var rows: []
    property bool picking: false // a filter of this list's own is on: rows say "Shown" or "Add"
    property var nameOf: (row) => row.id
    property var noteOf: (row) => ""
    property var tokens: (n) => String(n)
    property var colorOf: (account) => Ui.accent
    property bool open: false
    readonly property int most: 6
    readonly property real longest: rows.reduce((m, r) => Math.max(m, r.tokens), 0)
    readonly property real total: rows.reduce((s, r) => s + r.tokens, 0)
    signal toggled(string id)
    readonly property var keys: (open ? rows : rows.slice(0, most)).map(r => r.id)
    onKeysChanged: Usage.sync(shown, keys)
    ListModel { id: shown }
    spacing: 4
    Layout.preferredWidth: 1
    Layout.fillHeight: true

    Text { Layout.fillWidth: true; Layout.bottomMargin: 4; textFormat: Text.PlainText; text: list.title; elide: Text.ElideRight; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
    Repeater {
        model: shown
        B.AbstractButton {
            id: row
            required property string key
            readonly property var modelData: list.rows.find(r => r.id === key) || { id: key, tokens: 0, parts: [], shown: false }
            readonly property bool off: list.picking && !modelData.shown
            objectName: "usageRow"
            Layout.fillWidth: true
            Layout.leftMargin: -8
            Layout.rightMargin: -8
            implicitHeight: 42
            leftPadding: 8; rightPadding: 8
            hoverEnabled: true
            activeFocusOnTab: true
            Accessible.role: Accessible.CheckBox
            Accessible.checkable: true
            Accessible.checked: modelData.shown
            Accessible.name: list.nameOf(modelData) + ", " + figure.text + " " + share.text
            onClicked: list.toggled(modelData.id)
            Keys.onReturnPressed: list.toggled(modelData.id)
            background: Rectangle {
                radius: Math.max(Ui.smallRadius, 4)
                color: row.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
                border.color: row.visualFocus ? Ui.accent : "transparent"
                HoverHandler { cursorShape: Qt.PointingHandCursor }
            }
            contentItem: Item {
                Text {
                    id: name
                    y: 5
                    width: Math.min(implicitWidth, parent.width - figure.width - share.width - 16 - (note.text ? Math.min(note.implicitWidth, 80) + 6 : 0))
                    textFormat: Text.PlainText
                    text: list.nameOf(row.modelData)
                    elide: Text.ElideRight
                    color: row.off ? Ui.text : Ui.strong
                    font.pixelSize: Ui.fontBody
                }
                Text {
                    id: note
                    anchors { left: name.right; leftMargin: 6; baseline: name.baseline }
                    textFormat: Text.PlainText
                    text: list.noteOf(row.modelData)
                    color: Ui.text; opacity: 0.8
                    font.pixelSize: Ui.fontSmall
                }
                Text {
                    id: figure
                    anchors { right: share.left; rightMargin: 2; baseline: name.baseline }
                    textFormat: Text.PlainText
                    text: list.tokens(row.modelData.tokens)
                    color: row.off ? Ui.text : Ui.strong
                    font.pixelSize: Ui.fontBody
                    font.weight: row.off ? Font.Normal : Font.DemiBold
                }
                Text {
                    id: share
                    anchors { right: parent.right; baseline: name.baseline }
                    width: list.picking ? 46 : 38
                    horizontalAlignment: Text.AlignRight
                    textFormat: Text.PlainText
                    text: !list.picking ? Math.round(list.total > 0 ? 100 * row.modelData.tokens / list.total : 0) + "%" : row.modelData.shown ? qsTr("Shown") : qsTr("Add")
                    color: row.off ? (row.hovered ? Ui.accentInk : Ui.text) : Ui.text
                    font.pixelSize: Ui.fontSmall
                }
                UsageBar {
                    y: 28
                    width: parent.width
                    parts: row.modelData.parts
                    of: list.longest
                    colorOf: row.off ? (() => Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.6)) : list.colorOf
                }
            }
        }
    }
    PrimaryButton {
        visible: list.rows.length > list.most
        Layout.leftMargin: -8
        quiet: true; flat: true; implicitHeight: 28
        text: list.open ? qsTr("Show fewer") : qsTr("Show %1 more").arg(list.rows.length - list.most)
        onClicked: list.open = !list.open
    }
}
