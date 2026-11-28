pragma Singleton
import QtQuick

// Code blocks' folding and wrapping for the session, by message and block, so a block keeps
// them when its message scrolls out of the list (its items are destroyed) and comes back.
//   CodeState.put("1732791234567/2", { expanded: true, wrap: false })
QtObject {
    property var states: new Map()
    function get(key) { return key !== "" ? (states.get(key) ?? null) : null }
    function put(key, state) {
        if (key === "")
            return
        if (!states.has(key) && states.size >= 2000) // a long session's worth; start over
            states.clear()
        states.set(key, state)
    }
}
