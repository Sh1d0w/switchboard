import QtQuick

// Over a list for a moment after an answer: the answered row leaves and another comes under the
// pointer, and a double click's second one isn't for it.
//   Settle { id: settle; onDone: … }   settle.hold()
MouseArea {
    id: st
    property int ms: 700
    property double heldAt: 0
    property bool holding: false
    signal done()
    function hold() { heldAt = Date.now(); holding = true }
    anchors.fill: parent
    z: 1
    visible: holding
    Timer { // (by the clock: a Timer keeps the animations' time, which can run ahead of it)
        interval: 50; repeat: true; running: st.holding
        onTriggered: {
            const since = Date.now() - st.heldAt
            if (since >= 0 && since < st.ms) return
            st.holding = false
            st.done()
        }
    }
}
