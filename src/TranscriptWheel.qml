import QtQuick

// A transcript's mouse wheel (ChatPane's, OperatorPage's): notches scroll at once. The
// flickable's own wheel handling animates a ~300 ms timeline per notch, and contentHeight churn
// (rows realizing and wrapping as the view moves) cancels that timeline mid-notch, so the first
// notches from the end stall instead of moving. Writing contentY directly is immune to that.
// Touch, flicks and the scrollbar are not wheel events, so they keep the native handling.
// stepping(up) comes before the write (up: toward older rows; a list pinned to its end leaves
// the pin there, before the write realizes rows and moves its end), stepped() after.
// view: the list it scrolls (a handler declared in a Flickable hangs off its contentItem, so
// its parent is not the list).
//   ListView { id: list; TranscriptWheel { view: list; onStepping: (up) => … } }
WheelHandler {
    id: wh
    required property Flickable view
    signal stepping(bool up)
    signal stepped()
    // Not only Mouse (the default): Hyprland reports its seat's wheel as a TouchPad device, and
    // a handler left at the default declined every notch (the flickable's own animated wheel
    // took them, and its small steps from the end were pulled back to it).
    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
    onWheel: (event) => {
        // A touchpad gesture comes in phases and its pixel delta is the finger's travel (its
        // angle delta is a stand-in, pixels × 12). A wheel notch has no phase, and on Wayland
        // carries a pixel delta too (15 a notch) besides its angle (120): the angle is the
        // notch, 120 px. (Flickable's own rule.)
        const touch = event.phase !== Qt.NoScrollPhase && event.pixelDelta.y !== 0
        const dy = touch ? event.pixelDelta.y : event.angleDelta.y
        if (dy === 0)
            return
        const hi = view.contentHeight + view.originY - view.height
        const y = Math.max(view.originY, Math.min(hi, Math.round(view.contentY - dy)))
        if (y === view.contentY)
            return
        wh.stepping(y < view.contentY)
        view.contentY = y
        wh.stepped()
    }
}
