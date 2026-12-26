import QtQuick

// The one emphasised action on a surface; quiet for secondary ones (outlined), flat for
// actions repeated in rows (no outline until hovered). An icon can lead the label
// (icon: "plus") or follow it (trailingIcon: "external-link" for links that leave the app).
Rectangle {
    id: b
    property alias text: label.text
    property string icon: ""
    property string trailingIcon: ""
    property bool quiet: false
    property bool flat: false
    property color tone: Ui.accent // the fill of an emphasised button (Ui.bad: destructive)
    property bool busy: false
    readonly property bool pointed: hover.hovered || b.activeFocus && Ui.showsFocus // (for tooltips on it: keyboard focus shows them too)
    signal clicked()
    implicitWidth: content.implicitWidth + 30
    implicitHeight: 34
    radius: Math.max(Ui.smallRadius, 3)
    opacity: enabled ? 1 : 0.45
    color: quiet ? (hover.hovered ? Ui.lit : "transparent")
                 : (press.pressed ? Qt.darker(tone, 1.15) : hover.hovered ? Qt.lighter(tone, 1.08) : tone)
    border.color: !quiet || flat ? "transparent" : tone === Ui.accent ? Ui.line : Qt.rgba(tone.r, tone.g, tone.b, 0.6)
    border.width: 1
    scale: press.pressed ? 0.97 : 1
    Behavior on color { ColorAnimation { duration: Ui.fast } }
    Behavior on scale { NumberAnimation { duration: Ui.fast; easing.type: Easing.OutCubic } }
    readonly property color ink: b.quiet && b.tone !== Ui.accent ? b.tone : b.quiet ? (b.flat && !hover.hovered ? Ui.text : Ui.strong) : b.tone === Ui.accent ? Ui.accentText : Ui.bg
    Row {
        id: content
        anchors.centerIn: parent
        spacing: 6
        opacity: b.busy ? 0 : 1
        Behavior on opacity { NumberAnimation { duration: Ui.fast } }
        Icon { visible: b.icon !== ""; name: b.icon; size: 16; color: b.ink; anchors.verticalCenter: parent.verticalCenter }
        Text {
            textFormat: Text.PlainText
            id: label
            anchors.verticalCenter: parent.verticalCenter
            color: b.ink
            font.pixelSize: Ui.fontBody
            font.weight: Font.DemiBold
        }
        Icon { visible: b.trailingIcon !== ""; name: b.trailingIcon; size: 14; color: b.ink; anchors.verticalCenter: parent.verticalCenter }
    }
    Spinner { anchors.centerIn: parent; running: b.busy; size: 14; tint: b.quiet ? Ui.accent : Ui.accentText }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    // ReleaseWithinBounds takes the tap (an exclusive grab), so handlers under the button,
    // in a row around it or behind a popup, don't act on it too
    TapHandler { id: press; gesturePolicy: TapHandler.ReleaseWithinBounds; enabled: b.enabled && !b.busy; onTapped: b.clicked() }
    // (a held key presses once: a dialog that opens under it isn't answered by it)
    function pressKey(e) { if (!e.isAutoRepeat && !b.busy) b.clicked() }
    activeFocusOnTab: Ui.modals > 0 || activeFocus // (never taken from the item that has the focus)
    Keys.onReturnPressed: (e) => pressKey(e)
    Keys.onEnterPressed: (e) => pressKey(e)
    Keys.onSpacePressed: (e) => pressKey(e)
    FocusRing { corner: b.radius }
    Accessible.role: Accessible.Button
    Accessible.name: b.text
    Accessible.onPressAction: if (b.enabled && !b.busy) b.clicked()
}
