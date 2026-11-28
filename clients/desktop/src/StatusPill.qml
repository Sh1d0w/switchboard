import QtQuick

// The chat's state as a small pill: a breathing dot while working, plus what it's doing.
Rectangle {
    id: pill
    property string status: "idle"
    property string activity: ""
    readonly property bool working: status === "running" || status === "starting"
    readonly property color tint: working ? Ui.accent : status === "done" ? Ui.ok : status === "error" ? Ui.bad : Ui.muted
    implicitWidth: row.implicitWidth + 18
    implicitHeight: 20
    radius: 10
    color: Qt.rgba(tint.r, tint.g, tint.b, working ? 0.16 : 0.1)
    Behavior on color { ColorAnimation { duration: Ui.normal } }
    Behavior on implicitWidth { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
    clip: true
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 6
        StatusLamp { status: pill.status; anchors.verticalCenter: parent.verticalCenter }
        Text {
            textFormat: Text.PlainText
            text: pill.working ? (pill.status === "starting" ? qsTr("Starting container") : pill.activity ? pill.activity : qsTr("Working"))
                : ({ idle: qsTr("Ready"), done: qsTr("Finished"), stopped: qsTr("Stopped"), error: qsTr("Error") })[pill.status] || qsTr("Ready")
            color: Qt.lighter(pill.tint, 1.1)
            font.pixelSize: Ui.fontSmall
            elide: Text.ElideRight
            width: Math.min(implicitWidth, 360)
        }
    }
}
