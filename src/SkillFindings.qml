import QtQuick
import QtQuick.Layouts

// What Switchboard's automatic checks found in a skill from elsewhere (prompt injection, risky
// scripts), shown apart from anything an agent says about it. Patterns, not a verdict: a
// clean result says only that nothing matched. A finding opens its file (opened(path)).
ColumnLayout {
    id: sf
    property var findings: [] // [{file, line, kind, text, why}]
    property int more: 0       // found but not listed (the server lists 40)
    property bool canOpen: true
    signal opened(string path)
    spacing: 4
    readonly property var list: findings && findings.length !== undefined ? Array.prototype.slice.call(findings) : []

    RowLayout {
        Layout.fillWidth: true
        spacing: 7
        Icon { Layout.alignment: Qt.AlignTop; name: sf.list.length ? "shield" : "shield-check"; size: 14; color: sf.list.length ? Ui.warn : Ui.muted }
        Text {
            objectName: "skillFindingsTitle"
            Layout.fillWidth: true
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: sf.list.length === 0 ? qsTr("Automatic checks found nothing. They look for known patterns (hidden instructions, scripts that download and run code or reach for credentials), so read it anyway.")
                : (sf.list.length + sf.more === 1 ? qsTr("Automatic checks found 1 thing to look at") : qsTr("Automatic checks found %1 things to look at").arg(sf.list.length + sf.more))
                  + qsTr(" (patterns: a match can be harmless)")
            color: sf.list.length ? Ui.text : Ui.muted
            font.pixelSize: Ui.fontSmall
            font.weight: sf.list.length ? Font.DemiBold : Font.Normal
        }
    }
    Repeater {
        model: sf.list
        Rectangle {
            id: fr
            required property var modelData
            objectName: "skillFinding"
            readonly property bool openable: sf.canOpen && modelData.kind !== "binary"
            Layout.fillWidth: true
            implicitHeight: fcol.implicitHeight + 10
            radius: Math.max(Ui.smallRadius, 5)
            color: fh.hovered && openable ? Ui.selection : Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, 0.06)
            Behavior on color { ColorAnimation { duration: Ui.fast } }
            ColumnLayout {
                id: fcol
                x: 8; y: 5
                width: parent.width - 16
                spacing: 2
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    Text {
                        textFormat: Text.PlainText
                        text: fr.modelData.file + (fr.modelData.line ? ":" + fr.modelData.line : "")
                        color: Ui.strong
                        font.family: Ui.mono
                        font.pixelSize: Ui.fontSmall
                        elide: Text.ElideMiddle
                        Layout.maximumWidth: fcol.width * 0.45
                    }
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: fr.modelData.why
                        color: Ui.warn
                        font.pixelSize: Ui.fontSmall
                        elide: Text.ElideRight
                    }
                }
                Text {
                    visible: fr.modelData.kind !== "binary"
                    Layout.fillWidth: true
                    textFormat: Text.PlainText // (the skill's own text: never markup)
                    text: fr.modelData.text
                    color: Ui.muted
                    font.family: Ui.mono
                    font.pixelSize: Ui.fontSmall
                    elide: Text.ElideRight
                }
            }
            HoverHandler { id: fh; cursorShape: fr.openable ? Qt.PointingHandCursor : Qt.ArrowCursor }
            TapHandler { enabled: fr.openable; onTapped: sf.opened(fr.modelData.file) }
            KeyPress { enabled: fr.openable; onPressed: sf.opened(fr.modelData.file) }
            Accessible.role: Accessible.Button
            Accessible.name: fr.modelData.file + ": " + fr.modelData.why
        }
    }
    Text {
        objectName: "skillFindingsMore"
        visible: sf.more > 0
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: qsTr("…and %1 more, not listed here: open the files to read them.").arg(sf.more)
        color: Ui.muted
        font.pixelSize: Ui.fontSmall
    }
}
