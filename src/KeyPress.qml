import QtQuick

// Makes a row or a link that is clicked reachable from the keyboard inside a modal: Tab stops on
// it, Up and Down go to the ones beside it, Enter and Space press it. The rows of a ListView are
// one Tab stop, its current row (the first while it has none): a list remakes its rows as it
// scrolls, so their order in the focus chain isn't the one on screen.
//   KeyPress { onPressed: mv.openFile(path) }
Item {
    id: kp
    property bool inset: true
    property real corner: Ui.smallRadius
    signal pressed()
    anchors.fill: parent
    Accessible.role: parent && parent.Accessible.role === Accessible.CheckBox ? Accessible.CheckBox : Accessible.Button
    Accessible.name: !parent ? "" : parent.Accessible.name || parent.text || words(parent)
    Accessible.description: parent ? parent.Accessible.description : ""
    Accessible.checkable: !!parent && parent.Accessible.checkable
    Accessible.checked: !!parent && parent.Accessible.checked
    Accessible.focusable: true
    Accessible.onPressAction: if (kp.enabled) kp.pressed()
    Connections { // (having a handler is what offers it)
        target: kp.Accessible.checkable ? kp.Accessible : null
        function onToggleAction() { if (kp.enabled) kp.pressed() }
    }
    readonly property ListView view: parent ? parent.ListView.view : null
    activeFocusOnTab: activeFocus || Ui.modals > 0 && (!view || parent.ListView.isCurrentItem || view.currentIndex < 0 && parent.y === view.originY)
    onActiveFocusChanged: if (activeFocus && view && view.currentIndex < 0) view.currentIndex = view.indexAt(parent.x + 1, parent.y + 1)
    Connections { // (a list gives the focus to the row it makes current: on to here)
        target: kp.view ? kp.parent : null
        function onActiveFocusChanged() { if (kp.parent.activeFocus) kp.forceActiveFocus() }
    }
    // What the row shows, for one without a name of its own; its other controls have theirs.
    function words(item) {
        const out = []
        for (const c of item.children) {
            if (!c.visible || c.activeFocusOnTab) continue
            const own = c.textFormat === undefined ? "" : c.textFormat === Text.StyledText || c.textFormat === Text.RichText ? plain(c.text) : c.text
            const said = own.trim() || words(c)
            if (said) out.push(said)
        }
        return out.join(", ")
    }
    function plain(html) {
        const named = { lt: "<", gt: ">", quot: '"', nbsp: " ", amp: "&" }
        return html.replace(/<[^>]*>/g, "").replace(/&(lt|gt|quot|nbsp|amp);/g, (all, n) => named[n])
    }
    function press(e) { if (!e.isAutoRepeat) kp.pressed() }
    // (only between rows: past the last one the view scrolls)
    function step(e, forward) {
        for (let p = parent; p; p = p.parent)
            if (p.ownArrows) { e.accepted = false; return } // (a list of cards with controls in them: WorkPanel)
        if (view) {
            const to = view.currentIndex + (forward ? 1 : -1)
            e.accepted = to >= 0 && to < view.count
            if (!e.accepted) return
            const list = view // (this row may go as the list moves)
            list.currentIndex = to
            list.positionViewAtIndex(to, ListView.Contain)
            for (const c of list.currentItem.children)
                if (c.beside !== undefined) c.forceActiveFocus(forward ? Qt.TabFocusReason : Qt.BacktabFocusReason)
            return
        }
        const next = nextItemInFocusChain(forward)
        e.accepted = !!next && next.beside !== undefined
        if (e.accepted) next.forceActiveFocus(forward ? Qt.TabFocusReason : Qt.BacktabFocusReason)
    }
    readonly property bool beside: true
    Keys.onReturnPressed: (e) => press(e)
    Keys.onEnterPressed: (e) => press(e)
    Keys.onSpacePressed: (e) => press(e)
    Keys.onDownPressed: (e) => step(e, true)
    Keys.onUpPressed: (e) => step(e, false)
    FocusRing { inset: kp.inset; corner: kp.corner }
}
