import QtQuick
import Switchboard
import QtQuick.Controls
import QtQuick.Layouts

// The changed files of a diff, one row each: the path, its review comments (when counts are
// given), and "+added −removed" or "binary". Shared by a request's Changes and the approval
// card's diff (StagedDiff.qml). Paths are agent-written: plain text only.
ListView {
    id: fl
    property var files: []
    property int selected: 0
    property string repo: ""        // with counts: whose comments
    property var counts: ({})       // "repo|path" -> {total, open}
    signal picked(int index)
    onSelectedChanged: currentIndex = selected // (the arrows go on from the open file)
    implicitHeight: Math.min(contentHeight, 180)
    clip: true
    model: KeyedModel { key: "path"; rows: fl.files } // (keyed: the rows stay while the agent commits more)
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}
    delegate: Rectangle {
        required property var modelData
        required property int index
        width: fl.width
        height: 28
        color: index === fl.selected ? Ui.fillHot : fh.hovered ? Ui.lit : "transparent"
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 14
            spacing: 8
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: modelData.path
                color: index === fl.selected ? Ui.strong : Ui.text
                font.pixelSize: Ui.fontBody
                font.family: Ui.mono
                elide: Text.ElideLeft
            }
            Row { // its review comments (accent while any is open)
                readonly property var n: fl.counts[fl.repo + "|" + modelData.path] || null
                visible: n !== null
                spacing: 3
                Icon { anchors.verticalCenter: parent.verticalCenter; name: "message-square"; size: 12; color: parent.n && parent.n.open ? Ui.accentInk : Ui.mutedOn(index === fl.selected) }
                Text { anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText; text: parent.n ? parent.n.total : ""; color: parent.n && parent.n.open ? Ui.accentInk : Ui.mutedOn(index === fl.selected); font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
            }
            Text { textFormat: Text.PlainText; visible: modelData.added >= 0; text: "+" + modelData.added; color: Ui.ok; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
            Text { textFormat: Text.PlainText; visible: modelData.removed >= 0; text: "−" + modelData.removed; color: Ui.bad; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
            Text { textFormat: Text.PlainText; visible: modelData.added < 0; text: qsTr("binary"); color: Ui.mutedOn(index === fl.selected); font.pixelSize: Ui.fontSmall }
        }
        HoverHandler { id: fh; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: fl.picked(index) }
        KeyPress { onPressed: fl.picked(index) }
    }
}
