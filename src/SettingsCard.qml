import QtQuick
import QtQuick.Layouts

// A card on a Settings page. Its content is a column inset by `padding`; a list card sets
// padding: 0 and spacing: 0 and lets its rows (SettingRow, SettingsListRow) inset
// themselves and draw the lines between them. A tone tints it (Ui.accent for a notice,
// Ui.warn, Ui.bad, Ui.ok).
//   SettingsCard { SettingRow { … } SettingRow { divider: true; … } }
Rectangle {
    id: card
    property int padding: 16
    property color tone: "transparent"
    property bool bare: false // its rows on the page itself, where a card would box a line or two
    readonly property bool tinted: tone.a > 0
    property alias spacing: body.spacing
    default property alias content: body.data
    Layout.fillWidth: true
    implicitHeight: body.implicitHeight + 2 * padding
    radius: Ui.cardCorner
    color: tinted ? Qt.rgba(tone.r, tone.g, tone.b, 0.08) : bare ? "transparent" : Ui.surface
    border.color: tinted || bare ? "transparent" : Ui.line
    Behavior on color { ColorAnimation { duration: Ui.normal } }
    Behavior on border.color { ColorAnimation { duration: Ui.normal } }
    ColumnLayout {
        id: body
        x: card.padding
        y: card.padding
        width: card.width - 2 * card.padding
        spacing: 12
    }
}
