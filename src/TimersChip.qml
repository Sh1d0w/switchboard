import QtQuick
import Switchboard
import QtQuick.Controls
import QtQuick.Layouts

// The open chat's timers (its agent asked to be woken later: docs concepts/timers.md), in the
// chat header: the next one's time and how many there are. Its tip lists them; a click opens
// the list (TimersList.qml), each with Cancel. Nothing with none. The notes are the agent's
// words: plain text.
Chip {
    id: chip
    objectName: "timersChip"
    readonly property var timers: backend.timers
    property double now: Date.now() // (the relative times are redrawn every 30 s)
    visible: timers.length > 0
    icon: "alarm-clock"
    text: timers.length > 0 ? backend.timerNext(timers[0], now) + (timers.length > 1 ? " · " + timers.length : "") : ""
    tint: Ui.accentInk
    clickable: true
    tip: list.visible ? "" : timers.length === 0 ? "" : qsTr("%n timer(s) · next %1", "", timers.length).arg(backend.timerNext(timers[0], now))
    onClicked: list.visible ? list.close() : list.open()

    // when next, and how often: "in 12m, then every 10m · fired 2 of 12" (the chip's own clock:
    // the tip reads it while the list is shut, and the list's refreshes only while it's open)
    function when(t) {
        const rep = backend.timerRepeat(t)
        return backend.timerNext(t, now) + (rep !== "" ? ", " + rep : "")
    }

    Timer {
        interval: 30000
        repeat: true
        running: chip.visible
        onTriggered: chip.now = Date.now()
    }
    onVisibleChanged: if (visible) now = Date.now()
    onTimersChanged: now = Date.now()
    Connections { target: backend; function onThreadSelected() { now = Date.now() } }

    readonly property alias open: list.visible
    function openList() { list.open() }
    TimersList {
        id: list
        y: chip.height + 6
        x: chip.width - width
    }
}
