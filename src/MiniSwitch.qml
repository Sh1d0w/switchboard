import QtQuick
import QtQuick.Controls

// A compact on/off switch for rows and headers: the knob slides, the track fills with the
// accent. Space or Enter toggles it when it has focus. toggled() reports the user's change
// (checked follows its binding otherwise).
Item {
    id: sw
    property bool checked: false
    property string tip: ""
    property string label: "" // what it switches, said by a screen reader (its row's title); else the tip
    property bool small: false
    signal toggled(bool on)
    implicitWidth: small ? 28 : 34
    implicitHeight: small ? 16 : 20
    activeFocusOnTab: true
    opacity: enabled ? 1 : 0.45
    function flip() { if (enabled) sw.toggled(!checked) }
    Keys.onSpacePressed: flip()
    Keys.onReturnPressed: flip()
    Accessible.role: Accessible.CheckBox
    Accessible.name: label !== "" ? label : tip
    Accessible.checkable: true
    Accessible.checked: checked
    Accessible.focusable: true
    Accessible.onToggleAction: flip()
    Accessible.onPressAction: flip()

    Rectangle {
        id: track
        anchors.fill: parent
        radius: height / 2
        color: sw.checked ? Ui.accent : Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, hover.hovered ? 0.42 : 0.3)
        border.color: sw.activeFocus ? Ui.strong : "transparent"
        border.width: sw.activeFocus ? 1 : 0
        Behavior on color { ColorAnimation { duration: Ui.normal } }
        Rectangle {
            id: knob
            width: track.height - 4
            height: width
            radius: width / 2
            y: 2
            x: sw.checked ? track.width - width - 2 : 2
            color: sw.checked ? Ui.accentText : Ui.strong
            Behavior on x { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
            Behavior on color { ColorAnimation { duration: Ui.normal } }
        }
    }
    HoverHandler { id: hover; cursorShape: sw.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor }
    TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: sw.flip() }
    ToolTip {
        id: tt
        visible: hover.hovered && sw.tip !== ""
        delay: 500
        text: sw.tip
        contentItem: Text { text: tt.text; textFormat: Text.PlainText; font: tt.font; wrapMode: Text.Wrap; color: Ui.strong }
    }
}
