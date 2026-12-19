import QtQuick
import QtQuick.Templates as T
import "qrc:/"

// The app's tooltip, for every ToolTip in it (the attached ToolTip.text and the few written out):
// the app's own raised surface, line and text colours, so it reads in the light theme as in the
// dark one. The window pins Material's dark theme (Main.qml) and Material's tooltip takes its
// text from the window's foreground but keeps its own grey, which gave dark text on grey in
// light. This file is the SwitchboardStyle style: main.cpp sets it over Material, which stays
// the style of every other control. Its width caps at 440 px (longer tips wrap) and it shows plain text; timing is Material's.
T.ToolTip {
    id: control

    // (by width: a wrapped tip's implicitWidth is its one-line width)
    x: parent ? (parent.width - width) / 2 : 0
    y: -height - 24
    width: Math.min(implicitWidth, 440)

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset, implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset, implicitContentHeight + topPadding + bottomPadding)

    margins: 12
    padding: 7
    horizontalPadding: 12

    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutsideParent | T.Popup.CloseOnReleaseOutsideParent

    enter: Transition { NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; easing.type: Easing.OutQuad; duration: Ui.normal } }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1.0; to: 0.0; easing.type: Easing.InQuad; duration: Ui.normal } }

    contentItem: Text {
        text: control.text
        textFormat: Text.PlainText // (titles, names and errors: never markup)
        font: control.font
        wrapMode: Text.Wrap
        color: Ui.strong
    }

    background: Rectangle {
        implicitHeight: 28
        color: Ui.raised
        border.color: Ui.line
        radius: Math.max(Ui.smallRadius, 4)
    }
}
