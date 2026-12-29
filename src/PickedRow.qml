import QtQuick

// The highlighted row of the composer's pickers (@, / and #), on Ui.raised. Not Ui.selection: a
// theme's selection can be the panel's own colour. The outline reads on it in any theme.
//   ListView { highlight: PickedRow {} }
Rectangle {
    radius: Ui.rowCorner
    color: Ui.fillHot
    border.width: 2
    border.color: Ui.accentInk
}
