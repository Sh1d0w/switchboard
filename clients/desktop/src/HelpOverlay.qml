import QtQuick
import QtQuick.Layouts

// Every shortcut, one keypress away.
Rectangle {
    id: help
    anchors.fill: parent
    color: Qt.rgba(0, 0, 0, 0.6)
    visible: opacity > 0
    opacity: 0
    z: 150
    Behavior on opacity { NumberAnimation { duration: Ui.normal } }
    function toggle() { opacity = opacity > 0 ? 0 : 1 }
    TapHandler { onTapped: help.opacity = 0 }
    Rectangle {
        anchors.centerIn: parent
        width: 440
        height: grid.implicitHeight + 64
        radius: Math.max(Ui.radius, 8)
        color: Ui.raised
        border.color: Ui.line
        Text { textFormat: Text.PlainText; x: 24; y: 18; text: qsTr("Keyboard"); color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold }
        GridLayout {
            id: grid
            x: 24; y: 50
            width: parent.width - 48
            columns: 2
            columnSpacing: 20
            rowSpacing: 7
            Repeater {
                model: [
                    ["Enter", qsTr("Send message")], ["Shift+Enter", qsTr("New line")],
                    ["Ctrl+K", qsTr("Switch model")], ["Ctrl+N", qsTr("New project")],
                    ["Ctrl+.", qsTr("Stop this chat")], ["Ctrl+Shift+>", qsTr("Stop chat and its helpers")],
                    ["Ctrl+I", qsTr("Needs you")], [[{ t: "Ctrl+", i: "arrow-up" }, { t: "Ctrl+", i: "arrow-down" }], qsTr("Previous / next chat")],
                    ["Ctrl+B", qsTr("Show or hide the side panel")], ["Ctrl+Shift+D", qsTr("Changes on the chat's branch")],
                    [[{ t: "", i: "arrow-up" }, { t: "", i: "arrow-down" }], qsTr("In Changes: move the line cursor (Shift: select lines)")],
                    [["C", "Enter"], qsTr("In Changes: comment on the line or lines")], [["N", "P"], qsTr("In Changes: next / previous comment")],
                    ["Ctrl+Enter", qsTr("In a comment: add it to your review (in the review's message: send it)")],
                    ["Ctrl+Shift+Enter", qsTr("In a comment: send it to the agent now")],
                    ["Ctrl+Shift+A", qsTr("Artifacts")], ["Ctrl+Shift+F", qsTr("Search and manage artifacts")], ["Ctrl+Shift+T", qsTr("Automations")], ["Ctrl+Shift+M", qsTr("Project memory")], ["Ctrl+Shift+P", qsTr("Pull requests")],
                    ["/", qsTr("At the start of a message: run one of the project's skills")], ["Ctrl+Shift+K", qsTr("Project skills")],
                    ["Ctrl+,", qsTr("Project settings")], ["Ctrl+Shift+S", qsTr("Settings: models and Git")],
                    ["Esc", qsTr("Close panel or dialog")], [["F1", "Ctrl+/"], qsTr("This help")], ["Ctrl+Q", qsTr("Quit")]
                ]
                delegate: RowLayout {
                    required property var modelData
                    Layout.columnSpan: 2
                    Layout.fillWidth: true
                    Row { // the keys, as key caps
                        Layout.preferredWidth: 150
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
                    Text { textFormat: Text.PlainText; text: modelData[1]; color: Ui.text; font.pixelSize: Ui.fontBody; Layout.fillWidth: true }
                }
            }
        }
    }
}
