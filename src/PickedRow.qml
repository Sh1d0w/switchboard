import QtQuick

// The highlighted row of a menu or a picker (the arrows' or the pointer's), on Ui.raised. Not
// Ui.selection: a theme's selection can be the panel's own colour. The outline reads on it in
// any theme.
//   ListView { highlight: PickedRow {} }
//   delegate: PickedRow { lit: menu.current === index; … }
Rectangle {
    property bool lit: true
    radius: Ui.rowCorner
    color: lit ? Ui.fillHot : "transparent"
    border.width: lit ? 2 : 0
    border.color: Ui.accentInk
}
