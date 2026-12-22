import QtQuick

// A model as a closed field names it: "Opus 5.6 · Claude Personal". The account gives way
// first (it shortens, then goes); the name shortens only when it can't fit alone.
Item {
    id: mt
    property string name: ""
    property string account: ""
    property bool gone: false // (the server no longer has it: said in the account's place)
    property int pixelSize: Ui.fontBody
    property string nameObject: ""
    readonly property string note: gone ? qsTr("not available") : account
    readonly property string full: note === "" ? name : name + " · " + note
    readonly property bool cut: nameText.truncated || (note !== "" && (!noteText.visible || noteText.truncated || noteShown !== note))
    // (a note that is itself "Opus 5.6 · Work" drops its account before it shortens)
    readonly property string noteShown: noteSize.advanceWidth <= room ? note : note.split(" · ")[0]
    TextMetrics { id: noteSize; font: noteText.font; text: mt.note }
    readonly property real gap: 5
    readonly property real nameWidth: nameText.implicitWidth
    // the width it uses of what it's offered: the name alone when the account doesn't fit
    function fit(offered) { return offered < Math.ceil(nameWidth) + dot.implicitWidth + 2 * gap + Math.min(36, noteSize.advanceWidth) ? Math.min(Math.ceil(nameWidth), offered) : offered }
    readonly property real room: width - nameText.implicitWidth - dot.implicitWidth - 2 * gap
    implicitWidth: Math.ceil(nameText.implicitWidth + (note === "" ? 0 : dot.implicitWidth + 2 * gap + noteSize.advanceWidth + 1))
    implicitHeight: nameText.implicitHeight
    Text {
        id: nameText
        objectName: mt.nameObject
        width: Math.min(Math.ceil(implicitWidth), mt.width)
        textFormat: Text.PlainText
        text: mt.name
        color: Ui.strong
        font.pixelSize: mt.pixelSize
        elide: Text.ElideRight
    }
    Text {
        id: dot
        x: nameText.width + mt.gap
        visible: noteText.visible
        text: "·"
        color: Ui.muted
        font.pixelSize: mt.pixelSize
    }
    Text {
        id: noteText
        objectName: mt.nameObject !== "" ? mt.nameObject + "Account" : ""
        x: dot.x + dot.implicitWidth + mt.gap
        visible: mt.note !== "" && (mt.room >= 36 || mt.room >= implicitWidth)
        width: Math.max(0, Math.min(Math.ceil(implicitWidth), mt.room))
        textFormat: Text.PlainText
        text: mt.noteShown
        color: mt.gone ? Ui.warn : Ui.muted
        font.pixelSize: mt.pixelSize
        elide: Text.ElideRight
    }
}
