import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Switchboard

// A browser's action log beside its page: what the agent did (and who else), oldest first, in the
// log's own words as plain text. The newest is picked out, and a click while its marker is on the
// page: the two light up together.
//   BrowserActions { actions: dev.actions; onPage: dev.lastClick.seq; mode: "Watching" }
Rectangle {
    id: panel
    required property var actions
    property int onPage: 0 // the click marked on the page: its row's seq (0: none)
    property string mode: "" // who has the browser
    property color tone: Ui.accentInk
    radius: Ui.cardCorner
    color: Ui.surface
    border.color: Ui.line

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: 53
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            spacing: 8
            Icon { name: "activity"; size: 18; color: panel.tone }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: qsTr("Actions")
                color: Ui.strong
                font.pixelSize: Ui.fontLarge
                font.weight: Font.DemiBold
            }
            Text {
                objectName: "browserActionsMode"
                textFormat: Text.PlainText
                text: panel.mode
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
            }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
        Text {
            objectName: "browserActionsEmpty"
            visible: log.count === 0
            Layout.fillWidth: true
            Layout.margins: 16
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: qsTr("The agent's navigations, clicks and typing show here. Typed text never does.")
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
        }
        ListView {
            id: log
            objectName: "browserActionList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 10
            Layout.rightMargin: 4
            Layout.topMargin: 8
            Layout.bottomMargin: 8
            clip: true
            model: panel.actions
            boundsBehavior: Flickable.StopAtBounds
            // follows the newest while it's at the end; a reader scrolled up stays where they are
            property bool pinned: true
            onMovementEnded: pinned = atYEnd
            onCountChanged: if (pinned) Qt.callLater(positionViewAtEnd)
            onHeightChanged: if (pinned) Qt.callLater(positionViewAtEnd)
            ScrollBar.vertical: ScrollBar { policy: log.contentHeight > log.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff; width: 6 }
            delegate: Rectangle {
                id: act
                objectName: "browserAction"
                required property int index
                required property double t
                required property string kind
                required property string by
                required property string text
                required property string url
                required property int seq
                readonly property bool mine: by === "you" || by === "user" // (the user's own: a second colour)
                readonly property bool newest: index === log.count - 1
                readonly property bool lit: seq > 0 && seq === panel.onPage
                readonly property color tone: kind === "blocked" ? Ui.warn : mine ? Ui.link : panel.tone
                readonly property color words: kind === "blocked" || mine || lit || newest ? tone : kind === "more" ? Ui.muted : Ui.text
                width: log.width - 6
                height: says.implicitHeight + 16
                radius: Ui.rowCorner
                color: lit || newest ? Qt.tint(Ui.surface, Qt.alpha(tone, 0.13)) : hover.hovered ? Qt.tint(Ui.surface, Ui.lit) : Ui.surface
                Behavior on color { enabled: !Ui.still; ColorAnimation { duration: Ui.fast } }
                HoverHandler { id: hover }
                Accessible.role: Accessible.ListItem
                Accessible.name: lit ? qsTr("%1, marked on the page").arg(line.text) : line.text
                Tip.shown: hover.hovered && line.truncated
                Tip.text: line.text

                Rectangle { // the line down to the next action
                    visible: !act.newest
                    x: 19; y: 31
                    width: 1
                    height: act.height - y + 6
                    z: 1
                    color: Ui.line
                }
                Item { // (the row's own corners, on its left edge)
                    width: 3; height: parent.height
                    clip: true
                    opacity: act.lit ? 1 : 0
                    Behavior on opacity { enabled: !Ui.still; NumberAnimation { duration: Ui.fast } }
                    Rectangle { width: act.width; height: act.height; radius: act.radius; color: act.tone }
                }
                Icon {
                    x: 12; y: 12
                    name: Res.actionIcon(act.kind)
                    size: 15
                    color: act.words === Ui.text ? Ui.muted : act.words
                }
                Column {
                    id: says
                    x: 41; y: 8
                    width: parent.width - x - 8
                    spacing: 2
                    Text {
                        objectName: "browserActionTime"
                        visible: text !== ""
                        textFormat: Text.PlainText
                        text: act.t > 0 ? Qt.formatTime(new Date(act.t), "hh:mm:ss") : ""
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                        font.family: Ui.mono
                    }
                    Text {
                        id: line
                        objectName: "browserActionText"
                        width: parent.width
                        textFormat: Text.PlainText
                        wrapMode: Text.WrapAtWordBoundaryOrAnywhere // (words whole; an address too long for a line breaks anywhere)
                        maximumLineCount: 4
                        elide: Text.ElideRight
                        text: Res.actionWords(act.kind, act.by, act.text, act.url)
                        color: act.words
                        font.pixelSize: Ui.fontBody
                        font.weight: act.lit || act.newest ? Font.DemiBold : Font.Normal
                    }
                }
            }
        }
    }
}
