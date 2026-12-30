import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Switchboard

// The chats Operator hears back from (switchboard-core: docs/site/reference/operator.md,
// "Following"): one line above its message box, and under a click the chats with their states,
// each with Stop following (the chat works on).
//   OperatorFollowing { conv: backend.operatorConversation; onOpenThread: (id) => … }
Item {
    id: fw
    objectName: "operatorFollowing"
    property var conv: ({})
    readonly property var chats: conv.following || []
    readonly property bool open: list.visible
    property int column: 800 // (the message box's: the line starts where it does)
    readonly property real inset: Math.max(20, Math.floor((width - column) / 2))
    signal openThread(string id)
    visible: chats.length > 0
    implicitHeight: visible ? 30 : 0
    onChatsChanged: if (chats.length === 0) list.close()

    function stateOf(s) { return ({ working: "working", asks: "needs", finished: "done", failed: "error", stopped: "stopped" })[s] || s }

    Rectangle {
        id: line
        objectName: "operatorFollowingLine"
        x: fw.inset
        width: Math.min(row.implicitWidth + 20, parent.width - 2 * fw.inset)
        height: 26
        radius: Ui.rowCorner
        color: lineHover.hovered || list.visible ? Ui.selection : "transparent"
        activeFocusOnTab: true
        function flip() { list.visible ? list.close() : list.open() }
        Keys.onSpacePressed: flip()
        Keys.onReturnPressed: flip()
        Accessible.role: Accessible.Button
        Accessible.name: label.text
        Accessible.onPressAction: flip()
        FocusRing {}
        HoverHandler { id: lineHover; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: line.flip() }
        RowLayout {
            id: row
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            spacing: 7
            Icon { name: fw.conv.following_paused ? "pause" : "eye"; size: 14; color: fw.conv.following_paused ? Ui.warn : Ui.muted }
            Text {
                id: label
                objectName: "operatorFollowingText"
                Layout.fillWidth: true
                textFormat: Text.PlainText
                elide: Text.ElideRight
                text: {
                    const n = fw.chats.length
                    const following = n === 1 ? qsTr("Following 1 chat") : qsTr("Following %1 chats").arg(n)
                    return fw.conv.following_paused ? following + " · " + qsTr("paused: their news waits for your next message") : following
                }
                color: fw.conv.following_paused ? Ui.warn : Ui.muted
                font.pixelSize: Ui.fontSmall
            }
            Icon { name: "chevron-down"; size: 14; color: lineHover.hovered ? Ui.strong : Ui.muted; rotation: list.visible ? 0 : 180 }
        }
    }

    Popup {
        id: list
        objectName: "operatorFollowingList"
        x: fw.inset
        y: -height - 4
        width: Math.min(440, fw.width - 2 * fw.inset)
        padding: 6
        margins: 8
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast } }
        exit: picking ? null : fade
        readonly property Transition fade: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
        property bool picking: false
        function pick(id) {
            picking = true // (closed at once: fading, it would take the keyboard back from the chat)
            close()
            picking = false
            fw.openThread(id)
        }
        background: Glass {}
        contentItem: Column {
            spacing: 2
            Text {
                x: 10
                width: parent.width - 20
                topPadding: 4
                bottomPadding: 4
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: qsTr("Operator hears back when one of these finishes, fails or asks you something.")
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
            }
            ListView {
                width: parent.width
                height: Math.min(contentHeight, 320)
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: KeyedModel { key: "chat"; rows: fw.chats }
                delegate: PickedRow {
                    id: chat
                    required property var modelData
                    objectName: "operatorFollowed"
                    width: ListView.view ? ListView.view.width : 0
                    implicitHeight: 46
                    lit: chatHover.hovered
                    HoverHandler { id: chatHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: list.pick(chat.modelData.chat) }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 6
                        spacing: 10
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: chat.modelData.title || chat.modelData.chat
                                color: Ui.strong
                                font.pixelSize: Ui.fontBody
                                elide: Text.ElideRight
                            }
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: chat.modelData.project_name || ""
                                color: Ui.mutedOn(chat.lit)
                                font.pixelSize: Ui.fontSmall
                                elide: Text.ElideRight
                            }
                        }
                        AgentState { agentState: fw.stateOf(chat.modelData.state) }
                        PrimaryButton {
                            objectName: "operatorUnfollow"
                            implicitHeight: 28
                            quiet: true
                            text: qsTr("Stop following")
                            onClicked: backend.unfollowOperatorChat(chat.modelData.chat)
                        }
                    }
                }
            }
        }
    }
}
