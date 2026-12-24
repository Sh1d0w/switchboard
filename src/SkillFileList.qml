import QtQuick
import QtQuick.Layouts

// A skill's files besides its SKILL.md (references, scripts, data): each with its kind and
// size; a text file opens (opened(path)). Paths are the skill's (or an agent's): plain text.
ColumnLayout {
    id: fl
    property var files: [] // [{path, size, exec, text, removed, changed}]
    property bool canOpen: true // (false once the copy it would open is gone)
    property int shown: 8 // rows before "Show all"
    property bool all: false
    signal opened(string path)
    spacing: 1
    visible: files.length > 0

    function sizeText(n) {
        return n >= 1048576 ? (n / 1048576).toFixed(1) + " MB" : n >= 1024 ? Math.round(n / 1024) + " KB" : n + " B"
    }
    readonly property int scripts: files.filter(f => f.exec && !f.removed).length
    readonly property int live: files.filter(f => !f.removed).length
    readonly property real total: files.reduce((s, f) => s + (f.removed ? 0 : (f.size || 0)), 0)

    RowLayout {
        Layout.fillWidth: true
        Layout.bottomMargin: 4
        spacing: 6
        Icon { name: "folder"; size: 13; color: Ui.muted }
        Text {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            text: (fl.live === 1 ? qsTr("1 file") : qsTr("%1 files").arg(fl.live)) + " · " + fl.sizeText(fl.total)
                  + (fl.scripts > 0 ? " · " + (fl.scripts === 1 ? qsTr("1 script") : qsTr("%1 scripts").arg(fl.scripts)) : "")
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
        }
    }
    Repeater {
        model: fl.all ? fl.files : fl.files.slice(0, fl.shown)
        Rectangle {
            id: row
            required property var modelData
            objectName: "skillFileRow"
            readonly property bool openable: fl.canOpen && !!modelData.text && !modelData.removed
            Layout.fillWidth: true
            implicitHeight: 26
            radius: Math.max(Ui.smallRadius, 5)
            color: rh.hovered && openable ? Ui.selection : "transparent"
            Behavior on color { ColorAnimation { duration: Ui.fast } }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 6
                anchors.rightMargin: 6
                spacing: 7
                Icon {
                    name: row.modelData.removed ? "trash-2" : row.modelData.exec ? "square-terminal" : !row.modelData.text ? "database"
                        : /\.(md|txt)$/i.test(row.modelData.path) ? "file-text" : "file-code"
                    size: 13
                    color: row.modelData.removed ? Ui.bad : row.modelData.exec ? Ui.warn : Ui.muted
                }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: row.modelData.path
                    color: row.modelData.removed ? Ui.muted : Ui.text
                    font.family: Ui.mono
                    font.pixelSize: Ui.fontSmall
                    font.strikeout: !!row.modelData.removed
                    elide: Text.ElideMiddle
                }
                Chip { implicitHeight: 16; visible: !!row.modelData.exec && !row.modelData.removed; text: qsTr("script"); tint: Ui.warn }
                Chip { implicitHeight: 16; visible: !row.modelData.text && !row.modelData.removed && row.modelData.text !== undefined; text: qsTr("data"); tint: Ui.muted }
                Chip { implicitHeight: 16; visible: !!row.modelData.changed && !row.modelData.removed; text: qsTr("changed by the agent"); tint: Ui.accent }
                Chip { implicitHeight: 16; visible: !!row.modelData.removed; text: qsTr("removed"); tint: Ui.bad }
                Text {
                    visible: !row.modelData.removed
                    textFormat: Text.PlainText
                    text: fl.sizeText(row.modelData.size || 0)
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                }
            }
            HoverHandler { id: rh; cursorShape: row.openable ? Qt.PointingHandCursor : Qt.ArrowCursor }
            TapHandler { enabled: row.openable; onTapped: fl.opened(row.modelData.path) }
            KeyPress { enabled: row.openable; onPressed: fl.opened(row.modelData.path) }
            Accessible.role: Accessible.Button
            Accessible.name: row.modelData.path
            Accessible.onPressAction: if (row.openable) fl.opened(row.modelData.path)
        }
    }
    Text {
        visible: fl.files.length > fl.shown
        Layout.leftMargin: 6
        Layout.topMargin: 2
        textFormat: Text.PlainText
        text: fl.all ? qsTr("Show fewer") : qsTr("Show all %1").arg(fl.files.length)
        color: moreH.hovered ? Ui.strong : Ui.accent
        font.pixelSize: Ui.fontSmall
        HoverHandler { id: moreH; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: fl.all = !fl.all }
        KeyPress { inset: false; onPressed: fl.all = !fl.all }
    }
}
