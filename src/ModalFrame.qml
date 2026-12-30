import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Every modal's frame: a header (title, a short note beside it, the X), a body as tall as its
// content until the window or 720 px stops it (then only the body scrolls), and a footer when
// there is something to do. Four widths, by what it holds:
//   small   one question and its answer: no X, no lines, Esc presses Cancel (pressEscape)
//   medium  a form or a list in one column
//   large   two columns, or a table
//   viewer  a document to read or watch: the window, less its margins
// The content scrolls in the frame's own view, or fills the body and scrolls itself (fill, with
// the height it would like in fillHeight).
//   ModalFrame { title: qsTr("Skills"); footer: [ PrimaryButton { … } ]; Text { … } }
Popup {
    id: frame
    property string size: "medium"
    property string title: ""
    property string titleName: "modalTitle" // (its object name, for tests)
    property string note: ""     // a count or a name, beside the title
    property color noteColor: Ui.muted
    property string help: ""     // the longer story, behind a help icon
    property string helpDoc: ""  // and its page in the docs
    property bool mono: false    // the title is a file's name
    property bool bare: false    // the content has its own header
    property bool full: false    // the whole window (a design canvas)
    property int fixedHeight: 0  // one height, whatever section shows
    property bool holdHeight: false // never shrinks while open (a search, tabs)
    property bool flush: false   // rows from edge to edge, not a form
    property real gap: 12        // between the body's items
    property real above: small ? 12 : flush ? 8 : 20
    property real below: small ? 0 : flush ? 8 : 20
    default property alias bodyItems: body.data
    property alias fill: fillBox.data
    property real fillHeight: 0
    property alias headerActions: headActions.data
    property alias footer: foot.main       // Cancel, then the one filled button
    property alias footerStart: foot.side  // anything that isn't the answer, at the left
    property bool footerShown: footer.length > 0 || footerStart.length > 0
    property string closeName: "modalClose"
    property bool closable: true // (false: an edit is open, its own buttons end it)
    property Item initialFocus: null
    // Something typed or running would be lost: a click outside does nothing
    property bool holdOpen: false
    property bool form: false    // has fields to type in (one that changed holds it open)
    property bool escapes: true  // Esc is the frame's (false: the content wants it first)
    readonly property bool touched: watch.touched
    function pressEscape() { close() }

    // What the arrows, Page Up and Page Down, Home and End scroll: the view the focus is in,
    // else the largest one that has more than it shows
    function scroller() {
        const more = (i) => i instanceof Flickable && i.visible && i.height > 0 && i.contentHeight > i.height + 1
        for (let p = focused; p && p !== scope; p = p.parent) if (more(p)) return p
        let best = null
        const look = (item) => {
            for (const c of item.children) {
                if (!c.visible) continue
                if (more(c) && (!best || c.width * c.height > best.width * best.height)) best = c
                look(c)
            }
        }
        look(scope)
        return best
    }
    function scrollToTop() { scroll.contentItem.contentY = 0 }
    function scrollToEnd() { const f = scroll.contentItem; f.contentY = Math.max(0, f.contentHeight - f.height) }
    // an item of the content, scrolled to the top of the view (as far as the content goes)
    function reveal(item) {
        const f = scroll.contentItem
        f.contentY = Math.max(0, Math.min(f.contentHeight - f.height, item.mapToItem(f.contentItem, 0, 0).y - 4))
    }

    // ---- its place and size ----
    readonly property bool small: size === "small"
    readonly property real winWidth: parent ? parent.width : 1200
    readonly property real winHeight: parent ? parent.height : 800
    readonly property real room: winHeight - 2 * Ui.modalMargin
    readonly property real cap: size === "viewer" ? room : Math.min(Ui.modalHeight, room)
    readonly property real bodyWant: fillBox.children.length > 0 ? fillHeight : body.implicitHeight + above + below
    readonly property real want: Math.ceil(head.height + bodyWant + foot.height)
    property real held: 0
    onWantChanged: if (visible && holdHeight) held = Math.max(held, Math.min(cap, want))
    parent: Overlay.overlay
    width: full ? winWidth : Math.min(Ui.modalWidth(size), winWidth - 2 * Ui.modalMargin)
    height: full ? winHeight : size === "viewer" ? room : fixedHeight > 0 ? Math.min(fixedHeight, room)
          : Math.max(Math.min(size === "medium" ? 240 : 0, cap), Math.min(held, cap), Math.min(want, cap))
    // Centred until it's in place; from then on its top edge stays, so rows that arrive late
    // grow it downwards (up only when the window's edge is near)
    property bool placed: false
    property real topY: 0
    x: Math.round((winWidth - width) / 2)
    y: full ? 0 : placed ? Math.max(Ui.modalMargin, Math.min(topY, winHeight - Ui.modalMargin - height)) : Math.round((winHeight - height) / 2)
    function settle() { if (opened) { topY = y; placed = true } }
    function recentre() { placed = false; Qt.callLater(settle) }
    onSizeChanged: recentre()
    onFullChanged: recentre()
    onWinHeightChanged: recentre()

    modal: true
    focus: true
    padding: 0
    closePolicy: small || holdOpen || touched ? Popup.NoAutoClose : Popup.CloseOnPressOutside
    Overlay.modal: ModalBackdrop {}
    background: Glass { radius: frame.full ? 0 : Ui.windowCorner; floats: !frame.full; solid: frame.size === "viewer"; over: 1 }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.modalIn }
        NumberAnimation { property: "scale"; from: 0.98; to: 1; duration: Ui.modalIn; easing.type: Easing.OutCubic }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.modalOut } }

    property bool counted: false
    readonly property bool topmost: Ui.openModals[Ui.openModals.length - 1] === frame
    onTopmostChanged: if (topmost) Qt.callLater(keepFocus)
    property bool keyBefore: false  // the keyboard led where it was opened from
    function tally(on) { if (on !== counted) { counted = on; Ui.openModals = on ? [...Ui.openModals, frame] : Ui.openModals.filter(m => m !== frame) } }
    onAboutToShow: {
        tally(true)
        keyBefore = Ui.keyFocus
        Ui.keyFocus = false
        watch.touched = false
        held = 0
        scrollToTop()
        takeFocus()
    }
    function takeFocus() { (initialFocus && initialFocus.enabled ? initialFocus : start).forceActiveFocus() }
    // (a search that shows once its list has come: unless the keyboard has gone on)
    onInitialFocusChanged: if (visible && initialFocus && focused === start) takeFocus()
    // Another modal or menu that closes hands the focus to the window: it comes back here
    function keepFocus() {
        if (!opened || !topmost || !focused) return
        if (containsItem(focused) && !focused.visible) { // (its page went; a list it was in mustn't hand it the focus again)
            focused.focus = false
            start.forceActiveFocus()
            return
        }
        for (let p = focused; p; p = p.parent) if (p === parent) return // (in this or another popup)
        scope.forceActiveFocus() // (to the control that had it, when that's still there)
        if (focused === scope || !focused.visible) takeFocus()
    }
    onOpened: { settle(); keepFocus() }
    onClosed: {
        if (topmost) Ui.keyFocus = Ui.modals > 1 && (keyBefore || Ui.keyFocus) // (back on what opened it, its ring too)
        tally(false)
        placed = false
    }
    Component.onDestruction: if (counted) { tally(false); if (Ui.modals === 0) Ui.keyFocus = false }

    contentItem: FocusScope {
        id: scope
        focus: true
        // (the window's own Esc shortcut never sees one pressed in a modal)
        Keys.onShortcutOverride: (e) => {
            if (e.key === Qt.Key_Tab || e.key === Qt.Key_Backtab || e.key === Qt.Key_Up || e.key === Qt.Key_Down) Ui.keyFocus = true
            e.accepted = e.key === Qt.Key_Escape && frame.escapes
        }
        Keys.onEscapePressed: (e) => { if (!frame.escapes) e.accepted = false; else if (!e.isAutoRepeat) frame.pressEscape() }
        Keys.onPressed: (e) => { // (what the focused control didn't take)
            const f = frame.scroller(), page = f ? f.height - 40 : 0
            const by = { [Qt.Key_Down]: 60, [Qt.Key_Up]: -60, [Qt.Key_PageDown]: page, [Qt.Key_PageUp]: -page, [Qt.Key_Home]: -Infinity, [Qt.Key_End]: Infinity }[e.key]
            if (!f || by === undefined || e.modifiers & ~Qt.KeypadModifier) { e.accepted = false; return }
            f.contentY = Math.max(f.originY, Math.min(f.contentY + by, f.originY + f.contentHeight - f.height))
        }

        Item { // (on top: a button that takes the press doesn't keep it from here)
            anchors.fill: parent
            z: 1000
            PointHandler { onActiveChanged: if (active) Ui.keyFocus = false }
        }
        // Tab goes on from here to the body's first control, then the footer (Cancel, the main
        // button, the side ones), then the header: the order of the items below
        Item {
            id: start
            Keys.onDownPressed: (e) => {
                const next = nextItemInFocusChain()
                e.accepted = false
                if (next.beside === undefined && frame.scroller()) return // (a text to read, not rows)
                for (let p = next; p; p = p.parent)
                    if (p === body || p === fillBox) { e.accepted = true; next.forceActiveFocus(Qt.TabFocusReason); return }
            }
        }
        ScrollView {
            id: scroll
            anchors { left: parent.left; right: parent.right; top: parent.top; bottom: parent.bottom; topMargin: head.height; bottomMargin: foot.height }
            visible: fillBox.children.length === 0
            contentWidth: availableWidth
            contentHeight: body.implicitHeight + frame.above + frame.below
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            clip: true
            ColumnLayout {
                id: body
                x: frame.flush ? 0 : 20
                y: frame.above
                width: scroll.availableWidth - 2 * x
                spacing: frame.gap
            }
        }
        Item {
            id: fillBox
            anchors { left: parent.left; right: parent.right; top: parent.top; bottom: parent.bottom; topMargin: head.height; bottomMargin: foot.height }
            visible: children.length > 0
            clip: !frame.full && !frame.bare
        }
        ModalFooter {
            id: foot
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: implicitHeight
            clip: true
            shown: frame.footerShown
            lined: !frame.small
            below: frame.small ? 20 : 13
            Behavior on implicitHeight { enabled: frame.opened; NumberAnimation { duration: Ui.modalOut; easing.type: Easing.OutCubic } }
        }
        Item {
            id: head
            width: parent.width
            height: frame.bare ? 0 : frame.small ? smallTitle.implicitHeight + 20 : 56
            visible: !frame.bare
            Text {
                id: smallTitle
                objectName: frame.small ? frame.titleName : ""
                visible: frame.small
                x: 20; y: 20
                width: parent.width - 40
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: frame.title
                color: Ui.strong
                font.pixelSize: Ui.fontLarge
                font.weight: Font.Bold
            }
            RowLayout {
                visible: !frame.small
                anchors.fill: parent
                anchors.leftMargin: 20
                anchors.rightMargin: 12
                spacing: 8
                Text {
                    objectName: frame.small ? "" : frame.titleName
                    Layout.fillWidth: !noteText.visible
                    Layout.maximumWidth: implicitWidth + 1
                    textFormat: Text.PlainText
                    text: frame.title
                    color: Ui.strong
                    font.pixelSize: Ui.fontLarge
                    font.weight: Font.Bold
                    font.family: frame.mono ? Ui.mono : Qt.application.font.family
                    elide: frame.mono ? Text.ElideMiddle : Text.ElideRight
                }
                InfoTip { objectName: "modalHelp"; visible: frame.help !== ""; text: frame.help; doc: frame.helpDoc }
                Text {
                    id: noteText
                    objectName: "modalNote"
                    visible: text !== ""
                    Layout.fillWidth: true
                    Layout.maximumWidth: implicitWidth + 1
                    textFormat: Text.PlainText
                    text: frame.note
                    color: frame.noteColor
                    font.pixelSize: Ui.fontBody
                    elide: Text.ElideRight
                }
                Item { Layout.fillWidth: true; Layout.horizontalStretchFactor: 1 }
                RowLayout { id: headActions; spacing: 8 }
                CloseButton { objectName: frame.closeName; visible: frame.closable; onClicked: frame.pressEscape() }
            }
            Rectangle { visible: !frame.small; y: parent.height - 1; width: parent.width; height: 1; color: Ui.line }
        }
    }

    // the control Tab came to, in view
    readonly property Item focused: visible ? scope.Window.activeFocusItem : null
    readonly property bool focusSeen: !focused || focused.visible
    onFocusSeenChanged: if (!focusSeen) Qt.callLater(keepFocus)
    function containsItem(item) { for (let p = item; p; p = p.parent) if (p === scope) return true; return false }
    property Item lastFocused: null // (the focus back on it, from another window, scrolls nothing)
    onFocusedChanged: {
        if (focused && focused !== scope && containsItem(focused)) {
            if (Ui.keyFocus && focused !== lastFocused) Qt.callLater(bringIn, focused)
            lastFocused = focused
        }
        Qt.callLater(keepFocus)
    }
    function bringIn(item) {
        for (let p = item ? item.parent : null; p && p !== scope; p = p.parent) {
            if (p.contentY === undefined || p.flickableDirection === undefined || p.height <= 0) continue
            const y = item.mapToItem(p.contentItem, 0, 0).y, low = p.originY || 0
            const to = item.height + 16 > p.height || y - 8 < p.contentY ? y - 8 : y + item.height + 8 > p.contentY + p.height ? y + item.height + 8 - p.height : p.contentY
            p.contentY = Math.max(low, Math.min(to, low + Math.max(0, p.contentHeight - p.height)))
        }
    }
    Connections { // a field of its own, typed in
        id: watch
        property bool touched: false
        target: frame.form && frame.focused && frame.focused.readOnly === false && frame.focused.cursorPosition !== undefined && frame.containsItem(frame.focused) ? frame.focused : null
        function onTextChanged() { watch.touched = true }
    }
}
