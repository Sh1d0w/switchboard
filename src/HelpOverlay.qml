import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Every shortcut, one keypress away, in four groups over two columns (one when narrow). The card
// fits the window: the descriptions wrap, and the list scrolls under the title when the window is short.
Rectangle {
    id: help
    anchors.fill: parent
    color: Qt.rgba(0, 0, 0, 0.6)
    visible: opacity > 0
    // (asked to show: a press while it fades goes by this, not by the opacity on its way)
    property bool shown: false
    opacity: shown ? 1 : 0
    z: 150
    Behavior on opacity { NumberAnimation { duration: Ui.normal } }
    function toggle() { shown = !shown }
    // a tap outside the card closes it (one inside, on the list or its scroll bar, doesn't)
    TapHandler {
        onTapped: (ev) => {
            const p = card.mapFromItem(help, ev.position)
            if (!card.contains(p))
                help.shown = false
        }
    }
    Rectangle {
        id: card
        objectName: "helpCard"
        anchors.centerIn: parent
        width: Math.min(940, help.width - 48)
        height: Math.min(list.contentHeight + 68, help.height - 48)
        radius: Math.max(Ui.radius, 8)
        color: Ui.raised
        border.color: Ui.line
        Text { textFormat: Text.PlainText; x: 24; y: 18; text: qsTr("Keyboard"); color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold }
        Flickable {
            id: list
            objectName: "helpList"
            anchors { left: parent.left; right: parent.right; top: parent.top; bottom: parent.bottom
                      leftMargin: 24; rightMargin: 12; topMargin: 50; bottomMargin: 18 }
            clip: true
            contentWidth: width
            contentHeight: rows.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            // (the bar sits in a fixed right margin, so showing it never re-wraps the rows)
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            GridLayout {
                id: rows
                width: list.width - 12
                columns: width >= 700 ? 2 : 1
                columnSpacing: 32
                rowSpacing: 18
                Repeater {
                    // two columns: Chat, Viewer and Video beside Navigate
                    model: [[
                        [qsTr("Chat"), [
                            [["Enter", "Ctrl+Enter"], qsTr("Send message / send now, stopping the agent's current step")], ["Shift+Enter", qsTr("New line")],
                            ["/", qsTr("At the start of a message: an action (/compact, /clear) or one of the project's skills")]]],
                        [qsTr("Viewer"), [
                            [[{ t: "", i: "arrow-up" }, { t: "", i: "arrow-down" }], qsTr("In Changes: move the line cursor (Shift: select lines)")],
                            [["C", "Enter"], qsTr("In Changes: comment on the line or lines")], [["N", "P"], qsTr("In Changes: next / previous comment")],
                            ["Ctrl+Enter", qsTr("In a comment: add it to your review (in the review's message: send it)")],
                            ["Ctrl+Shift+Enter", qsTr("In a comment: send it to the agent now")]]],
                        [qsTr("Video"), [
                            [["Space", "K", "M", "F"], qsTr("Play / pause, mute, fullscreen")],
                            [["J", "L", "Home", "End"], qsTr("Slower, faster, the start, the end")],
                            [[{ t: "", i: "arrow-left" }, { t: "", i: "arrow-right" }, ",", "."], qsTr("5 s back / forward (Shift: 1 s), one frame back / forward")],
                            [["P", "A", "I", "O", "X"], qsTr("Point, Area; a range's start, end, clear")],
                            [["[", "]", { t: "Alt+", i: "arrow-left" }, { t: "Alt+", i: "arrow-right" }], qsTr("Previous / next note, previous / next version")],
                            [["N", "Enter", "Ctrl+Enter"], qsTr("The note field, add the note, send the changes")]]]
                    ], [
                        [qsTr("Navigate"), [
                            ["Ctrl+E", qsTr("Go to a coordinator or agent: any project's, filtered as you type")],
                            ["Ctrl+P", qsTr("The project's and the chat's actions: pull requests, artifacts, memory, skills, settings")],
                            ["Ctrl+D", qsTr("Dashboard: an overview across projects")],
                            ["Ctrl+O", qsTr("Operator: ask the server's assistant (when the server has it)")],
                            ["Ctrl+A", qsTr("Automations (in a text field: select all)")],
                            ["Ctrl+M", qsTr("Machines (the server's owner)")],
                            ["Ctrl+,", qsTr("Settings")],
                            ["Esc", qsTr("Close panel or dialog (in a video first: the shape, the range, fullscreen)")], [["Ctrl+?", "F1"], qsTr("This help")], ["Ctrl+Q", qsTr("Quit")]]],
                        [qsTr("Control Room"), [
                            [[{ t: "", i: "arrow-up" }, { t: "", i: "arrow-down" }, "Enter"], qsTr("Move through the runs, questions or workflows; open one")],
                            ["Esc", qsTr("From a run: back to the list it was opened from")]]]
                    ]]
                    delegate: ColumnLayout { // a column of groups
                        required property var modelData
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1 // (the two columns share the width evenly)
                        Layout.alignment: Qt.AlignTop
                        spacing: 18
                        Repeater {
                            model: parent.modelData
                            delegate: ColumnLayout { // a group: its name, then its keys
                                required property var modelData
                                Layout.fillWidth: true
                                spacing: 7
                                Text {
                                    objectName: "helpGroup"
                                    textFormat: Text.PlainText
                                    text: parent.modelData[0]
                                    color: Ui.muted
                                    font.pixelSize: Ui.fontSmall
                                    font.weight: Font.DemiBold
                                    font.capitalization: Font.AllUppercase
                                    font.letterSpacing: 0.8
                                }
                                Repeater {
                                    model: parent.modelData[1]
                                    delegate: RowLayout {
                                        required property var modelData
                                        Layout.fillWidth: true
                                        spacing: 16
                                        Row { // the keys, as key caps
                                            Layout.preferredWidth: Math.max(146, implicitWidth) // (the widest keys, so the words line up)
                                            Layout.alignment: Qt.AlignTop
                                            spacing: 4
                                            Repeater {
                                                model: [].concat(modelData[0])
                                                KeyCap {
                                                    required property var modelData
                                                    text: typeof modelData === "string" ? modelData : modelData.t
                                                    icon: typeof modelData === "string" ? "" : modelData.i
                                                    tint: Ui.strong
                                                }
                                            }
                                        }
                                        Text {
                                            objectName: "helpDesc"
                                            textFormat: Text.PlainText
                                            text: modelData[1]
                                            color: Ui.text
                                            font.pixelSize: Ui.fontBody
                                            wrapMode: Text.Wrap
                                            Layout.fillWidth: true
                                            Layout.preferredWidth: 1 // (not the unwrapped width: the row wraps to fit)
                                            Layout.alignment: Qt.AlignTop
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
