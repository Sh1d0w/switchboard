import QtQuick

// A destructive action that asks once more inline: the first click arms it for a few
// seconds and changes its label, the second click does it. No modal dialog needed.
PrimaryButton {
    id: cb
    property string confirmText: qsTr("Click again to confirm")
    property bool armed: false
    property string idleText: ""
    signal confirmed()
    quiet: !armed
    flat: true // inline in rows
    tone: Ui.bad
    Component.onCompleted: idleText = text
    onArmedChanged: text = armed ? confirmText : idleText
    onClicked: {
        if (armed) { armed = false; confirmed() }
        else { armed = true; disarm.restart() }
    }
    Timer { id: disarm; interval: 3500; onTriggered: cb.armed = false }
}
