import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import Switchboard

// One file's diff with review comments, GitHub style: both line numbers, additions and
// deletions tinted, and a "+" on the hovered line to comment on it. Press the "+" (or a line
// number) and drag across the gutter for a range. Comments show as threads under their last
// line; ones whose code is gone sit in "Outdated comments" at the end.
// Keys (when the diff itself has focus, not a box in it): Up/Down move the line cursor,
// Shift+Up/Down select lines, Enter or C comments, N / P jump to the next / previous comment,
// Esc clears.
FocusScope {
    id: dv
    property string repo: ""
    property string commit: ""      // the branch tip the diff shows (new comments anchor to it)
    property var file: null         // {path, patch, added, removed}
    property bool truncated: false
    property bool reviewable: true // false: a diff to read only, no comments or comment boxes
    property bool keepScroll: reviewable // where each file was scrolled to (Review.scroll)
    property string emptyText: qsTr("No text changes: a binary file or a mode change.")
    readonly property string path: file ? file.path : ""
    readonly property string fileKey: repo + "|" + path
    readonly property var rows: dm.rows

    DiffModel { id: dm; patch: dv.file ? (dv.file.patch || "") : "" }

    // Syntax colours (the code blocks' highlighter): each side of each hunk is coloured as one
    // piece of code (strings and comments spanning lines read right; each hunk starts afresh),
    // then shown per row. Not kept in the highlighter's cache: a diff changes every turn.
    readonly property string lang: { const m = /\.([A-Za-z0-9+_-]+)$/.exec(path); return m ? m[1].toLowerCase() : "" }
    function htmlLines(side) {
        return dm.sideHunks(side).map(code => code === "" ? []
            : markdown.highlight(code, lang, 0, false).split("</p>").slice(0, -1).map(p => p.replace("line-height:128%", "") + "</p>"))
    }
    readonly property var newHtml: (dm.rows, theme.accent, htmlLines("new"))
    readonly property var oldHtml: (dm.rows, theme.accent, htmlLines("old"))

    // the line numbers' column width (both columns), from the largest number shown
    readonly property int digits: {
        let m = 1
        for (let i = rows.length - 1; i >= 0 && i >= rows.length - 400; --i) m = Math.max(m, rows[i].old, rows[i].new)
        return Math.max(3, String(m).length)
    }
    TextMetrics { id: tm; font.family: Ui.mono; font.pixelSize: Ui.fontSmall; text: "0" }
    readonly property int numW: Math.ceil(tm.advanceWidth * digits) + 14
    readonly property int gutterW: numW * 2
    readonly property int lineH: Math.ceil(tm.height) + 4

    // ---- review threads on this file ----
    readonly property var fileComments: reviewable ? Review.forFile(repo, path) : []
    // Where the threads go, by comment id: row -> [ids]; the rest (outdated, or lines this diff
    // doesn't show) go last. Reassigned only when a thread moves, appears or goes, so a reply
    // or a state change updates the threads in place (each looks its comment up by id) and a
    // box being typed in keeps its focus.
    property var placed: ({ byRow: {}, rest: [] })
    property string placedKey: ""
    function place() {
        const byRow = {}, rest = []
        for (const c of fileComments) {
            const row = c.outdated ? -1 : dm.rowFor(c.side, c.line_end)
            if (row < 0) { rest.push(c.id); continue }
            if (!byRow[row]) byRow[row] = []
            byRow[row].push(c.id)
        }
        const key = JSON.stringify([byRow, rest])
        if (key === placedKey) return
        // the comment the keyboard is in goes or moves: the keyboard stays with the diff, there
        let id
        for (let p = Window.activeFocusItem; p && p !== dv && id === undefined; p = p.parent) id = p.commentId
        if (id !== undefined && Ui.within(list, Window.activeFocusItem)) {
            const rowOf = (at) => at.rest.includes(id) ? rows.length : Number(Object.keys(at.byRow).find(r => at.byRow[r].includes(id)) ?? -1)
            const was = rowOf(placed), now = rowOf({ byRow: byRow, rest: rest })
            if (was !== now) {
                takeKeys()
                jumpRow = now >= 0 ? now : was
                cursor = Math.min(jumpRow, rows.length - 1)
            }
        }
        placedKey = key
        placed = { byRow: byRow, rest: rest }
    }
    function takeKeys() { keys.forceActiveFocus() }
    onFileCommentsChanged: place()
    // This file's comment box, and the row it sits under. When the branch moved since the box
    // opened, it stays on its lines only if their code is still there; otherwise it's stale
    // and waits at the end of the file (composerRow -1).
    readonly property var composer: reviewable ? (Review.composers, Review.composerFor(repo, path)) : null
    property int composerRow: -1
    function placeComposer() {
        const c = composer
        if (!c) { composerRow = -1; return }
        const row = dm.rowFor(c.side, c.line_end)
        if (c.commit !== commit && commit !== "") {
            const lines = (c.snippet || "").split("\n")
            let same = row >= 0
            for (let i = 0; same && i < lines.length && i <= c.line_end - c.line_start; ++i) {
                const r = dm.rowFor(c.side, c.line_start + i)
                same = r >= 0 && rows[r].text.replace(/\s+$/, "") === lines[i].replace(/\s+$/, "")
            }
            if (!same) { composerRow = -1; return }
            c.commit = commit // its code is where it was: it moves on to this tip
        }
        composerRow = row
    }
    // the box closed (added, sent or cancelled): the keys go back to the diff, on its line
    property bool hadComposer: false
    onComposerChanged: {
        placeComposer()
        if (!composer && hadComposer && visible) Qt.callLater(() => keys.forceActiveFocus()) // (after the box is gone)
        hadComposer = composer !== null
    }

    // ---- line selection (drag in the gutter, or Shift+arrows) ----
    // the hovered line: from the gutter's handler while the mouse is over the numbers, else
    // from the lines' own (two sources, so neither clears what the other just set)
    property int gutterRow: -1
    property int codeRow: -1
    readonly property int hoverRow: gutter.pressed ? gutterRow : codeRow
    // the diff's own keys and its cursor work only while the diff itself has the focus (not
    // a box or thread in it), and leave Ctrl/Alt/Meta shortcuts alone
    readonly property bool keysHere: keys.activeFocus
    property int cursor: -1
    property int selFrom: -1
    property int selTo: -1
    property bool dragging: false
    property int flashRow: -1
    readonly property int selLo: Math.min(selFrom, selTo)
    readonly property int selHi: Math.max(selFrom, selTo)
    function inSelection(i) {
        if (selFrom >= 0) return i >= selLo && i <= selHi
        if (composer && composerRow >= 0) { // the commented range stays marked while writing
            const l = composer.side === "old" ? rows[i].old : rows[i].new
            const other = composer.side === "old" ? rows[i].kind === "add" : rows[i].kind === "del"
            return !other && l >= composer.line_start && l <= composer.line_end && i <= composerRow
        }
        return false
    }
    function clearSelection() { selFrom = -1; selTo = -1 }
    function openComposerOn(lo, hi) {
        const a = dm.anchor(lo, hi)
        if (!a.side) return
        Review.openComposer(repo, path, commit, a)
        clearSelection()
        cursor = a.row
    }

    function step(from, dir) { // the next commentable row
        for (let i = from + dir; i >= 0 && i < rows.length; i += dir)
            if (dm.commentable(i)) return i
        return from
    }
    function moveCursor(dir, extend) {
        jumpRow = -1
        const start = cursor < 0 ? (dir > 0 ? step(-1, 1) : step(rows.length, -1)) : step(cursor, dir)
        if (extend) {
            if (selFrom < 0) selFrom = cursor < 0 ? start : cursor
            selTo = start
        } else {
            clearSelection()
        }
        cursor = start
        list.positionViewAtIndex(cursor, ListView.Contain)
    }
    function jumpThread(dir) {
        const at = Object.keys(placed.byRow).map(Number).sort((a, b) => a - b)
        if (!at.length) return
        let next = dir > 0 ? at.find(k => k > cursor) : at.slice().reverse().find(k => k < cursor)
        if (next === undefined) next = dir > 0 ? at[0] : at[at.length - 1]
        cursor = jumpRow = next
        list.positionViewAtIndex(next, ListView.Center)
    }
    property int jumpRow: -1 // the comment last gone to (N, P, the review bar): Tab goes into it

    // Tab between the rows with comments or a box, by line: the list makes its rows as it
    // scrolls, so their order in the focus chain isn't the one on screen, and far ones aren't
    // made. Gates at both ends of what's in a row lead on from it (the footer: after the last row).
    function goBoxes(from, forward) {
        const at = new Set(Object.keys(placed.byRow).map(Number))
        if (composer && composerRow >= 0) at.add(composerRow)
        if (placed.rest.length > 0 || composer && composerRow < 0) at.add(rows.length)
        const order = [...at].sort((a, b) => forward ? a - b : b - a)
        const to = order.find(r => forward ? r > from : r < from)
        if (to === undefined) {
            if (forward) end.nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
            else keys.forceActiveFocus(Qt.BacktabFocusReason)
            return
        }
        if (to === rows.length) list.positionViewAtEnd()
        else list.positionViewAtIndex(to, ListView.Contain)
        const row = to === rows.length ? list.footerItem : list.itemAtIndex(to)
        if (row) (forward ? row.before : row.after).nextItemInFocusChain(forward).forceActiveFocus(forward ? Qt.TabFocusReason : Qt.BacktabFocusReason)
        else takeKeys()
    }
    component Gate: Item {
        property int row: 0
        property bool forward: false
        activeFocusOnTab: activeFocus || Ui.modals > 0
        onActiveFocusChanged: if (activeFocus) dv.goBoxes(row, forward)
    }

    // Opened from a file:line chip in the chat: scroll there and flash it.
    function reveal(side, line, commentId) {
        const c = commentId ? fileComments.find(x => x.id === commentId) : null
        const row = c && c.outdated ? -1 : dm.rowFor(side, line)
        if (row < 0) {
            if (c) {
                Review.setOutdatedOpen(fileKey, true)
                Qt.callLater(() => list.positionViewAtEnd())
                takeKeys()
                jumpRow = rows.length
            }
            return
        }
        cursor = row
        flashRow = row
        flash.restart()
        Qt.callLater(() => list.positionViewAtIndex(row, ListView.Center))
        takeKeys()
        if (c) jumpRow = row
    }
    Timer { id: flash; interval: 1400; onTriggered: dv.flashRow = -1 }

    // ---- the scroll position survives reloads and file switches (by line, not pixels) ----
    property bool restoring: false
    Connections {
        target: dm
        function onAboutToReset() {
            if (Ui.within(list, list.Window.activeFocusItem)) dv.takeKeys() // (its rows are made anew)
            dv.jumpRow = -1
            dv.restoring = true; dv.gutterRow = -1; dv.codeRow = -1; dv.clearSelection()
        }
        function onRowsChanged() { dv.placedKey = ""; dv.place(); Qt.callLater(dv.placeComposer); Qt.callLater(dv.restoreScroll) } // (the box: once the tip has changed too)
    }
    function saveScroll() {
        if (restoring || !path || rows.length === 0 || !keepScroll) return
        const i = list.indexAt(10, list.contentY + 1)
        if (i < 0) return
        const it = list.itemAtIndex(i)
        Review.scroll[fileKey] = { old: rows[i].old, new: rows[i].new, text: rows[i].text, offset: it ? list.contentY - it.y : 0 }
    }
    function restoreScroll() {
        const s = keepScroll ? Review.scroll[fileKey] : null
        cursor = -1
        if (s) {
            // the same code nearest where it was (lines above it may have come or gone), else
            // the same line number
            let i = -1, best = 1e9
            const at = s.new > 0 ? dm.rowFor("new", s.new) : dm.rowFor("old", s.old)
            for (let k = 0; k < rows.length; ++k) {
                if (rows[k].text !== s.text) continue
                const d = Math.abs(k - (at >= 0 ? at : k))
                if (d < best) { best = d; i = k }
            }
            if (i < 0) i = at
            if (i >= 0) {
                list.positionViewAtIndex(i, ListView.Beginning)
                list.contentY += s.offset
            } else {
                list.positionViewAtBeginning()
            }
        } else {
            list.positionViewAtBeginning()
        }
        restoring = false
    }

    // What has the keyboard for the diff: in front of the list, which would hand it on to whatever
    // in it had it last
    Item {
        id: keys
        objectName: "diffKeys"
        anchors.fill: parent
        focus: true
        activeFocusOnTab: activeFocus || Ui.modals > 0 && dv.rows.length > 0
        Keys.forwardTo: [list]
        Keys.onTabPressed: (e) => {
            e.accepted = Ui.modals > 0 && !(e.modifiers & ~Qt.KeypadModifier)
            if (e.accepted) dv.goBoxes(dv.jumpRow - 1, true)
        }
        onActiveFocusChanged: if (!activeFocus) dv.jumpRow = -1
    }
    ListView {
        id: list
        anchors.fill: parent
        clip: true
        model: dv.rows
        boundsBehavior: Flickable.StopAtBounds
        interactive: !dv.dragging
        cacheBuffer: 600
        bottomMargin: dv.reviewable && Review.drafts.length > 0 ? 160 : 24 // room above the review bar
        ScrollBar.vertical: ScrollBar {}
        onContentYChanged: if (!dv.restoring) Qt.callLater(dv.saveScroll)
        highlightFollowsCurrentItem: false

        Keys.onPressed: (e) => {
            if (!dv.keysHere || (e.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))) return
            const shift = e.modifiers & Qt.ShiftModifier
            if (e.key === Qt.Key_Down || e.key === Qt.Key_J) { dv.moveCursor(1, shift); e.accepted = true }
            else if (e.key === Qt.Key_Up || e.key === Qt.Key_K) { dv.moveCursor(-1, shift); e.accepted = true }
            else if ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter || e.key === Qt.Key_C) && dv.cursor >= 0 && dv.reviewable) {
                if (dv.selFrom >= 0) dv.openComposerOn(dv.selLo, dv.selHi)
                else dv.openComposerOn(dv.cursor, dv.cursor)
                e.accepted = true
            }
            else if (e.key === Qt.Key_N) { dv.jumpThread(1); e.accepted = true }
            else if (e.key === Qt.Key_P) { dv.jumpThread(-1); e.accepted = true }
            else if (e.key === Qt.Key_Escape && (dv.selFrom >= 0 || dv.cursor >= 0)) { dv.clearSelection(); dv.cursor = dv.jumpRow = -1; e.accepted = true }
        }

        delegate: Column {
            id: rowItem
            required property var modelData
            required property int index
            readonly property string kind: modelData.kind
            readonly property bool isLine: kind === "add" || kind === "del" || kind === "ctx"
            readonly property bool selected: isLine && dv.inSelection(index)
            readonly property bool hovered: dv.hoverRow === index && !dv.dragging
            readonly property bool cursorHere: dv.cursor === index && dv.keysHere
            readonly property var threads: dv.placed.byRow[index] || []
            readonly property alias lineHeight: line.height
            readonly property bool boxed: threads.length > 0 || dv.composerOpenHere(index)
            readonly property alias before: rowBefore
            readonly property alias after: rowAfter
            width: list.width

            Rectangle {
                id: line
                objectName: "diffLine"
                width: parent.width
                height: rowItem.kind === "hunk" ? dv.lineH + 10 : Math.max(dv.lineH, code.implicitHeight)
                color: rowItem.kind === "add" ? Qt.rgba(Ui.ok.r, Ui.ok.g, Ui.ok.b, 0.10)
                     : rowItem.kind === "del" ? Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.10)
                     : rowItem.kind === "hunk" ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.07) : "transparent"

                // the line-number gutter (a stronger tint of the line's colour)
                Rectangle {
                    width: dv.gutterW
                    height: parent.height
                    visible: rowItem.kind !== "hunk"
                    color: rowItem.kind === "add" ? Qt.rgba(Ui.ok.r, Ui.ok.g, Ui.ok.b, 0.16)
                         : rowItem.kind === "del" ? Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.16) : Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.05)
                    Row {
                        Repeater {
                            model: [rowItem.modelData.old, rowItem.modelData.new]
                            Text {
                                required property var modelData
                                width: dv.numW
                                height: dv.lineH
                                rightPadding: 8
                                verticalAlignment: Text.AlignVCenter
                                horizontalAlignment: Text.AlignRight
                                textFormat: Text.PlainText
                                text: modelData > 0 ? modelData : ""
                                color: rowItem.selected || rowItem.hovered ? Ui.text : Ui.muted
                                opacity: rowItem.selected || rowItem.hovered ? 1 : 0.75
                                font.family: Ui.mono
                                font.pixelSize: Ui.fontSmall
                            }
                        }
                    }
                }
                Text { // +, -, or a space
                    x: dv.gutterW + 6
                    height: dv.lineH
                    visible: rowItem.isLine
                    verticalAlignment: Text.AlignVCenter
                    textFormat: Text.PlainText
                    text: rowItem.kind === "add" ? "+" : rowItem.kind === "del" ? "−" : ""
                    color: rowItem.kind === "add" ? Ui.ok : Ui.bad
                    font.family: Ui.mono
                    font.pixelSize: Ui.fontSmall
                }
                Text {
                    id: code
                    x: rowItem.kind === "hunk" ? 12 : dv.gutterW + 20
                    width: parent.width - x - 10
                    anchors.verticalCenter: rowItem.kind === "hunk" ? parent.verticalCenter : undefined
                    topPadding: 2
                    bottomPadding: 2
                    // coloured when the highlighter gave this line, plain otherwise
                    readonly property string html: rowItem.kind === "del" ? ((dv.oldHtml[rowItem.modelData.h] || [])[rowItem.modelData.oi] || "")
                                                 : rowItem.isLine ? ((dv.newHtml[rowItem.modelData.h] || [])[rowItem.modelData.ni] || "") : ""
                    textFormat: html !== "" ? Text.RichText : Text.PlainText
                    text: html !== "" ? html : rowItem.modelData.text
                    wrapMode: Text.WrapAnywhere
                    color: rowItem.kind === "hunk" ? Ui.accentInk : rowItem.kind === "meta" ? Ui.muted : Ui.text
                    font.family: Ui.mono
                    font.pixelSize: Ui.fontSmall
                    font.italic: rowItem.kind === "meta"
                }

                // selected lines: an accent wash and a bar at the edge
                Rectangle {
                    anchors.fill: parent
                    color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, rowItem.selected ? 0.16 : dv.flashRow === rowItem.index ? 0.28 : 0)
                    Behavior on color { ColorAnimation { duration: Ui.slow } }
                }
                Rectangle {
                    width: 3; height: parent.height
                    color: Ui.accent
                    opacity: rowItem.selected || rowItem.cursorHere ? 1 : 0
                    Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                }
                Rectangle { // the keyboard cursor: a quiet outline
                    anchors.fill: parent
                    color: "transparent"
                    border.width: 1
                    border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.6)
                    visible: rowItem.cursorHere
                }

                // the "+" that opens a comment box (pressed through the gutter handler below)
                Rectangle {
                    id: plus
                    objectName: "diffPlus"
                    z: 1 // (over the gutter, which would take the pointer)
                    readonly property bool shown: dv.reviewable && rowItem.isLine && (rowItem.hovered || rowItem.cursorHere) && !rowItem.selected && !dv.composerOpenHere(rowItem.index)
                    x: dv.gutterW + 1 // over the +/- column, clear of the line numbers
                    y: (dv.lineH - height) / 2
                    width: 18; height: 18
                    radius: Ui.thumbCorner
                    color: plusHover.hovered ? Ui.stepped(Ui.accent, Ui.accentText, 1.12) : Ui.accent
                    opacity: shown ? 1 : 0
                    scale: shown ? 1 : 0.6
                    visible: opacity > 0
                    Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                    Behavior on scale { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutBack } }
                    Icon { anchors.centerIn: parent; name: "message-square-plus"; size: 12; color: Ui.accentText }
                    HoverHandler { id: plusHover; cursorShape: Qt.PointingHandCursor }
                    Tip.shown: plusHover.hovered
                    Tip.text: qsTr("Comment on one or more lines")
                }

                HoverHandler { onHoveredChanged: if (hovered) dv.codeRow = rowItem.index; else if (dv.codeRow === rowItem.index) dv.codeRow = -1 }
                // the gutter of a code line points (its threads and boxes below don't)
                Item {
                    width: dv.gutterW + 20
                    height: parent.height
                    HoverHandler { cursorShape: rowItem.isLine ? Qt.PointingHandCursor : Qt.ArrowCursor }
                }
                TapHandler {
                    onTapped: { dv.takeKeys(); dv.jumpRow = -1; if (rowItem.isLine) dv.cursor = rowItem.index }
                }
            }

            Gate { id: rowBefore; visible: rowItem.boxed; row: rowItem.index }
            Repeater { // this line's threads
                model: KeyedModel { rows: rowItem.threads } // (keyed: a reply being written stays when another comment comes or goes)
                ReviewThread {
                    required property var modelData
                    width: rowItem.width
                    commentId: modelData
                }
            }
            Loader { // the comment box, under the range's last line
                width: rowItem.width
                active: dv.composerOpenHere(rowItem.index)
                visible: active
                onActiveChanged: if (!active) focus = false // (a closed box keeps no focus in the diff)
                sourceComponent: ReviewComposer {
                    composer: dv.composer
                    drafts: Review.drafts.length
                    onCancelled: Review.closeComposer(dv.repo, dv.path)
                }
            }
            Gate { id: rowAfter; visible: rowItem.boxed; row: rowItem.index; forward: true }
        }

        footer: Column {
            width: list.width
            readonly property bool boxed: dv.placed.rest.length > 0 || dv.composer !== null && dv.composerRow < 0
            readonly property alias before: footBefore
            readonly property alias after: footAfter
            Gate { id: footBefore; visible: parent.boxed; row: dv.rows.length }
            Text {
                textFormat: Text.PlainText
                visible: dv.truncated
                width: parent.width
                padding: 12
                text: qsTr("The diff is long; it was cut short here.")
                color: Ui.warn
                font.pixelSize: Ui.fontSmall
            }
            Loader { // a box whose lines the branch moved away from (see placeComposer)
                width: parent.width
                active: dv.composer !== null && dv.composerRow < 0 && dv.rows.length > 0
                visible: active
                onActiveChanged: if (!active) focus = false // (a closed box keeps no focus in the diff)
                sourceComponent: ReviewComposer {
                    composer: dv.composer
                    stale: true
                    drafts: Review.drafts.length
                    onCancelled: Review.closeComposer(dv.repo, dv.path)
                }
            }
            OutdatedSection {
                width: parent.width
                comments: dv.placed.rest
                fileKey: dv.fileKey
            }
            Gate { id: footAfter; visible: parent.boxed; row: dv.rows.length; forward: true }
        }
    }
    Item { // (Shift+Tab into the diff from what follows it)
        id: end
        activeFocusOnTab: activeFocus || Ui.modals > 0 && dv.rows.length > 0
        onActiveFocusChanged: if (activeFocus) dv.goBoxes(Infinity, false)
    }
    function composerOpenHere(i) { return composer !== null && composerRow === i }

    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        y: 24
        visible: dv.file !== null && dv.rows.length === 0
        textFormat: Text.PlainText
        text: dv.emptyText
        color: Ui.muted
        font.pixelSize: Ui.fontBody
    }

    FocusRing { target: keys; inset: true; visible: keys.activeFocus && Ui.keyFocus } // (in the chat its line shows it)

    // One handler over the gutter for presses: press starts a comment, a drag across line
    // numbers selects a range (Shift+click extends one), release opens the box. It takes no
    // hover, so the lines (the "+") and the threads under it get theirs; a press on a thread
    // or a box goes through to it.
    MouseArea {
        id: gutter
        enabled: dv.reviewable // (a diff to read only takes no comments)
        x: 0
        width: dv.gutterW + 20 // the numbers and the "+"
        height: list.height
        hoverEnabled: false
        preventStealing: true
        property int lastRow: -1
        function rowAt(y) { // a code line under y (not a thread or box below it), or -1
            const p = list.contentItem.mapFromItem(gutter, 10, y)
            const i = list.indexAt(p.x, p.y)
            if (i < 0) return -1
            const it = list.itemAtIndex(i)
            if (!it || p.y - it.y > it.lineHeight) return -1
            return dm.commentable(i) ? i : -1
        }
        onPositionChanged: (m) => {
            const r = rowAt(m.y)
            dv.gutterRow = r
            if (!pressed) return
            if (r >= 0) { dv.selTo = r; lastRow = r }
            autoScroll.dir = m.y < 24 ? -1 : m.y > height - 24 ? 1 : 0
        }
        onPressed: (m) => {
            const r = rowAt(m.y)
            if (r < 0) { m.accepted = false; return }
            keys.forceActiveFocus()
            if ((m.modifiers & Qt.ShiftModifier) && dv.cursor >= 0) dv.selFrom = dv.cursor
            else dv.selFrom = r
            dv.selTo = r
            lastRow = r
            dv.dragging = true
        }
        onReleased: {
            autoScroll.dir = 0
            dv.dragging = false
            if (dv.selFrom >= 0) dv.openComposerOn(dv.selLo, dv.selHi)
        }
        onCanceled: { autoScroll.dir = 0; dv.dragging = false; dv.clearSelection() }
        Timer {
            id: autoScroll
            property int dir: 0
            interval: 30
            repeat: true
            running: dir !== 0
            onTriggered: {
                list.contentY = Math.max(list.originY, Math.min(list.contentY + dir * 14, list.contentHeight + list.originY - list.height + list.bottomMargin))
                const r = gutter.rowAt(dir < 0 ? 4 : gutter.height - 4)
                if (r >= 0) dv.selTo = r
            }
        }
    }
}
