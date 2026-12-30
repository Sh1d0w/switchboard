import QtQuick

// The one emphasised action on a surface; quiet for secondary ones (a soft fill), flat for
// actions repeated in rows (no fill until hovered). An icon can lead the label
// (icon: "plus") or follow it (trailingIcon: "external-link" for links that leave the app).
// busy: an arc in place of the label; with busyLabel in place of the icon (the label names the wait).
Rectangle {
    id: b
    property alias text: label.text
    property string icon: ""
    property string trailingIcon: ""
    property bool quiet: false
    property bool flat: false
    property color tone: Ui.accent // the fill of an emphasised button (Ui.bad: destructive)
    property bool busy: false
    property bool busyLabel: false
    property bool still: false // (the arc doesn't turn)
    readonly property bool hovered: hover.hovered
    readonly property bool pointed: hover.hovered || b.activeFocus && Ui.showsFocus // (for tooltips on it: keyboard focus shows them too)
    signal clicked()
    implicitWidth: content.implicitWidth + 30
    implicitHeight: 34
    radius: height / 2
    opacity: enabled || !quiet || busy ? 1 : 0.45
    readonly property bool off: !enabled && !quiet && !busy // (busy: its spinner is on its own fill)
    color: off ? Ui.fill : quiet ? (hover.hovered ? Ui.fillHot : flat ? "transparent" : Ui.fill)
                 : (press.pressed ? Ui.stepped(tone, ink, 1.15) : hover.hovered ? Ui.stepped(tone, ink, 1.08) : tone)
    scale: press.pressed ? 0.97 : 1
    Behavior on color { ColorAnimation { duration: Ui.fast } }
    Behavior on scale { NumberAnimation { duration: Ui.fast; easing.type: Easing.OutCubic } }
    readonly property color ink: b.off ? Qt.alpha(Ui.text, 0.45) : b.quiet && b.tone !== Ui.accent ? b.tone : b.quiet ? (b.flat && !hover.hovered ? Ui.text : Ui.strong) : b.tone === Ui.accent ? Ui.accentText : Ui.bg
    Row {
        id: content
        anchors.centerIn: parent
        spacing: 6
        opacity: b.busy && !b.busyLabel ? 0 : 1
        Behavior on opacity { NumberAnimation { duration: Ui.fast } }
        Item {
            visible: b.icon !== ""
            width: 16; height: 16
            anchors.verticalCenter: parent.verticalCenter
            Icon { visible: !arc.running; name: b.icon; size: 16; color: b.ink }
            Spinner { id: arc; objectName: "busyArc"; anchors.centerIn: parent; running: b.busy && b.busyLabel && waited.over; still: b.still; size: 14; tint: b.ink }
        }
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
    Timer { // (a quick answer never flashes the arc)
        id: waited
        property bool over: false
        interval: 200
        running: b.busy && b.busyLabel
        onRunningChanged: if (running) over = false
        onTriggered: over = true
    }
    Spinner { anchors.centerIn: parent; running: b.busy && !b.busyLabel; still: b.still; size: 14; tint: b.quiet ? Ui.accentInk : Ui.accentText }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    // ReleaseWithinBounds takes the tap (an exclusive grab), so handlers under the button,
    // in a row around it or behind a popup, don't act on it too
    TapHandler { id: press; gesturePolicy: TapHandler.ReleaseWithinBounds; enabled: b.enabled && !b.busy; onTapped: b.clicked() }
    // (a held key presses once: a dialog that opens under it isn't answered by it)
    function pressKey(e) { if (!e.isAutoRepeat && !b.busy) b.clicked() }
    activeFocusOnTab: Ui.tabStops || activeFocus // (never taken from the item that has the focus)
    Keys.onReturnPressed: (e) => pressKey(e)
    Keys.onEnterPressed: (e) => pressKey(e)
    Keys.onSpacePressed: (e) => pressKey(e)
    FocusRing { corner: b.radius }
    Accessible.role: Accessible.Button
    Accessible.name: b.text
    Accessible.onPressAction: if (b.enabled && !b.busy) b.clicked()
}
