import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Every shortcut, one keypress away, in four groups over two columns (one when narrow): the
// descriptions wrap, and the list scrolls when the window is short.
ModalFrame {
    id: help
    size: "large"
    title: qsTr("Keyboard shortcuts")
    closeName: "helpClose"
    // (asked to show: a press while it fades goes by this, not by the opacity on its way)
    property bool shown: false
    onAboutToShow: shown = true
    onAboutToHide: shown = false
    function toggle() { if (shown) close(); else open() }
    GridLayout {
        id: rows
        Layout.fillWidth: true
        columns: help.width >= 780 ? 2 : 1
        columnSpacing: 32
        rowSpacing: 18
        Repeater {
            // two columns: Chat, Viewer and Video beside Navigate
            model: [[
                [qsTr("Chat"), [
                    [["Enter", "Ctrl+Enter"], qsTr("Send message / send now, stopping the agent's current step")], ["Shift+Enter", qsTr("New line")],
                    ["/", qsTr("At the start of a message: an action (/compact, /clear) or one of the project's skills")]]],
                [qsTr("Viewer"), [
                    [[{ t: "", i: "arrow-up" }, { t: "", i: "arrow-down" }], qsTr("In a diff: move the line cursor (Shift: select lines)")],
                    [["C", "Enter"], qsTr("In a diff: comment on the line or lines")], [["N", "P"], qsTr("In a diff: next / previous comment")],
                    ["Ctrl+Enter", qsTr("In a comment: add it to your review (in the review's message: send it)")],
                    ["Ctrl+Shift+Enter", qsTr("In a comment: send it to the agent now")],
                    [["+", "-", "0", "1"], qsTr("In a picture: zoom in / out, fit, actual size")],
                    [["PgUp", "PgDn", "Home", "End"], qsTr("In a zoomed picture: move up / down, to the top, to the end")]]],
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
                    ["Esc", qsTr("Close panel or dialog (in a video first: the shape, the range, fullscreen)")], [["Ctrl+?", "F1"], qsTr("This help")], ["Ctrl+Q", qsTr("Quit")]]]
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
                            color: Ui.secondary
                            font.pixelSize: Ui.fontBody
                        }
                        Repeater {
                            model: parent.modelData[1]
                            delegate: RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                spacing: 16
                                Row { // the keys, as key caps
                                    Layout.preferredWidth: Math.max(158, implicitWidth) // (the widest keys, so the words line up)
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
