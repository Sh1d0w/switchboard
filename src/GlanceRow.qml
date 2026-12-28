import QtQuick
import QtQuick.Layouts

// A row of a list at a glance (the Dashboard's cards, the Overview panel): hover lights it, a
// tap or, with the keyboard focus on it, Enter or Space acts. The lists are KeyedModels: the
// arrays behind them are rebuilt on every event while agents work, and a row that stays must
// keep its item, or its light drops out and fades back in under a resting pointer.
//   GlanceRow { onTapped: backend.selectThread(id); Text { … } }
Rectangle {
    id: rowItem
    readonly property bool lit: rowHover.hovered
    readonly property bool pointed: lit || (rowItem.activeFocus || key.activeFocus) && Ui.showsFocus // (for tooltips on it)
    // a stop for the Overview panel's arrow keys (a row that does nothing on a tap still is one)
    readonly property bool glanceStop: true
    property bool actionable: true // false: no pointing hand, and a tap does nothing
    property bool keyed: false     // reached with Tab and the arrows, in a modal
    property bool chosen: false    // what it opened shows beside it
    property string accessibleName: ""
    default property alias content: rowBox.data
    property alias padding: rowBox.anchors.leftMargin
    signal tapped()
    Layout.fillWidth: true
    implicitHeight: 44
    radius: Ui.rowCorner
    color: rowHover.hovered || chosen ? Ui.selection : "transparent"
    Behavior on color { ColorAnimation { duration: Ui.fast } }
    activeFocusOnTab: false
    Accessible.role: Accessible.Button
    Accessible.name: accessibleName || key.words(rowBox)
    Accessible.focusable: true
    Accessible.onPressAction: if (actionable) rowItem.tapped()
    Keys.onReturnPressed: if (actionable) rowItem.tapped()
    Keys.onEnterPressed: if (actionable) rowItem.tapped()
    Keys.onSpacePressed: if (actionable) rowItem.tapped()
    RowLayout { id: rowBox; anchors.fill: parent; anchors.leftMargin: 8; anchors.rightMargin: anchors.leftMargin; spacing: 10 }
    // the keyboard's place: the composer's focus colour, inside the row
    Rectangle {
        anchors.fill: parent
        visible: rowItem.activeFocus
        radius: rowItem.radius
        color: "transparent"
        border.width: 2
        border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.75)
    }
    property alias rowKey: key
    KeyPress { id: key; enabled: rowItem.keyed; Accessible.ignored: !rowItem.keyed; onPressed: rowItem.tapped() }
    HoverHandler { id: rowHover; cursorShape: rowItem.actionable ? Qt.PointingHandCursor : Qt.ArrowCursor }
    TapHandler { onTapped: if (rowItem.actionable) rowItem.tapped() }
}
