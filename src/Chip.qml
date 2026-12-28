import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import Switchboard

// A compact pill: model names, capability flags, presets.
Rectangle {
    id: chip
    property alias text: label.text
    property alias elide: label.elide
    property color tint: Ui.muted
    property bool filled: false
    property bool plain: false // its glyph and words alone, in a row of facts
    property color ink: tint // the text's and icon's colour
    property bool clickable: false
    property string tip: ""
    property string ariaName: "" // when the text hides (a tight form), the reader still gets a name
    signal clicked()
    property string icon: "" // optional, before the text (a name from src/icons)
    property string icon2: "" // optional, a second icon after the first (the resources chip's kinds)
    property bool turning: false // the first icon turns (a loader: something getting ready)
    property bool fading: false // the first icon slowly dims and comes back (something waiting its turn)
    // when > 0 the chip never grows past it and its text elides (a long repository name would
    // otherwise paint past its cell and under the header's buttons); the tip and ariaName carry
    // the full name
    property int maximumWidth: -1
    onTurningChanged: if (!turning) firstIcon.rotation = 0
    onFadingChanged: if (!fading) firstIcon.opacity = 1
    width: maximumWidth > 0 ? Math.min(content.implicitWidth + 2 * pad, maximumWidth) : implicitWidth
    implicitWidth: content.implicitWidth + 2 * pad
    readonly property int pad: plain ? 0 : 7
    implicitHeight: 20
    clip: true
    radius: clickable ? height / 2 : Ui.thumbCorner
    color: plain ? "transparent" : filled ? hover.hovered && clickable ? Qt.alpha(tint, 0.2) : Ui.chipFill(tint)  : hover.hovered && clickable ? Ui.fillHot : Ui.fill
    Behavior on color { ColorAnimation { duration: Ui.fast } }
    Row {
        id: content
        anchors.verticalCenter: parent.verticalCenter
        anchors.left: parent.left
        anchors.leftMargin: chip.pad // the chip's padding, from the left: when capped the text elides
                              // at the right edge instead of the row centre-splitting its overflow
        spacing: 4
        Icon {
            id: firstIcon
            anchors.verticalCenter: parent.verticalCenter
            visible: chip.icon !== ""
            name: chip.icon
            size: 12
            color: label.color
            RotationAnimation on rotation { running: chip.turning && chip.visible; from: 0; to: 360; duration: 1100; loops: Animation.Infinite }
            SequentialAnimation on opacity { running: chip.fading && chip.visible; loops: Animation.Infinite; NumberAnimation { to: 0.45; duration: 1600; easing.type: Easing.InOutQuad } NumberAnimation { to: 1; duration: 1600; easing.type: Easing.InOutQuad } }
        }
        Icon {
            anchors.verticalCenter: parent.verticalCenter
            visible: chip.icon2 !== ""
            name: chip.icon2
            size: 12
            color: label.color
        }
        Text {
            textFormat: Text.PlainText
            id: label
            anchors.verticalCenter: parent.verticalCenter
            color: chip.plain ? chip.ink : Ui.chipInk(chip.ink)
            font.pixelSize: Ui.fontSmall
            elide: Text.ElideRight
            // from maximumWidth, not from the chip's own width: that width is derived from this
            // text's, and reading it back here is a binding loop Qt breaks with a zero width
            width: chip.maximumWidth > 0
                ? Math.max(0, Math.min(implicitWidth, chip.maximumWidth - 2 * chip.pad - (chip.icon !== "" ? 16 : 0) - (chip.icon2 !== "" ? 16 : 0)))
                : implicitWidth
        }
    }
    HoverHandler { id: hover; cursorShape: chip.clickable ? Qt.PointingHandCursor : Qt.ArrowCursor }
    TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; enabled: chip.clickable; onTapped: chip.clicked() }
    // A clickable chip is a button to a screen reader, and its tip its description (its
    // colour and icon say nothing there). With tabStop, Tab reaches it too (a ring shows
    // where) and Enter or Space clicks.
    property bool tabStop: false
    activeFocusOnTab: clickable && (tabStop || Ui.tabStops || activeFocus)
    Keys.onReturnPressed: (e) => { if (clickable) clicked(); else e.accepted = false }
    Keys.onEnterPressed: (e) => { if (clickable) clicked(); else e.accepted = false }
    Keys.onSpacePressed: (e) => { if (clickable) clicked(); else e.accepted = false }
    Rectangle { // (inside: the chip clips)
        visible: chip.activeFocus && chip.clickable && Ui.showsFocus
        anchors.fill: parent
        radius: chip.radius
        color: "transparent"
        border.color: Ui.strong
        border.width: 2
    }
    Accessible.role: clickable ? Accessible.Button : Accessible.StaticText
    Accessible.name: chip.ariaName !== "" ? chip.ariaName : label.text
    Accessible.description: chip.tip
    Accessible.focusable: clickable && tabStop
    Accessible.onPressAction: if (clickable) clicked()
    // the tip shows as plain text, whatever it holds (file names from repositories)
    Tip.shown: hover.hovered || chip.activeFocus && Ui.showsFocus
    Tip.text: chip.tip
}
