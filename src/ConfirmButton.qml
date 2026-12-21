import QtQuick

// A destructive action that asks once more inline: the first click arms it for a few
// seconds and changes its label, the second click does it. No modal dialog needed. A
// second click within half a second (a double click) doesn't count. While it asks, the
// question follows confirmText ("Stop all 2?" as a third starts: it would stop 3).
PrimaryButton {
    id: cb
    property string confirmText: qsTr("Click again to confirm")
    property bool armed: false
    property string idleText: ""
    property double armedAt: 0
    signal confirmed()
    quiet: !armed
    flat: true // inline in rows
    tone: Ui.bad
    Component.onCompleted: idleText = text
    onArmedChanged: text = armed ? confirmText : idleText
    onConfirmTextChanged: if (armed) text = confirmText
    onVisibleChanged: if (!visible) armed = false // (a hidden view reused for the next item mustn't come back armed)
    onClicked: {
        if (armed) { if (Date.now() - armedAt >= 500) { armed = false; confirmed() } }
        else { armed = true; armedAt = Date.now(); disarm.restart() }
    }
    Timer { id: disarm; interval: 3500; onTriggered: cb.armed = false }
}
