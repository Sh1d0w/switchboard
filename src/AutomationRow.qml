import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One automation in the list: its switch, name and when it runs next (right, so the list
// answers "when"), then its timetable in words and how its last run went. Run now shows on hover. Names are the user's or an agent's words:
// plain text throughout.
Item {
    id: row
    property var a: ({})
    property real now: Date.now()
    property bool selected: false
    property bool current: false // the keyboard's row
    signal clicked()
    signal toggled(bool on)
    signal runNow()
    implicitHeight: 52

    readonly property var last: a.last || null
    readonly property bool running: (a.running_thread || "") !== ""
    readonly property bool agentMade: (a.created_by || "user") !== "user"
    readonly property var lastLook: {
        if (!last) return null
        const st = last.status, at = last.ended || last.started || 0
        const ago = schedule.ago(at, now)
        if (st === "done") return { color: Ui.ok, lamp: "done", text: last.answered ? qsTr("answered %1").arg(ago) : qsTr("ok %1").arg(ago) }
        if (st === "needs_you") return { color: Ui.warn, lamp: "error", text: qsTr("needs you") }
        if (st === "error" || st === "stopped") return { color: Ui.bad, lamp: "error", text: (st === "stopped" ? qsTr("stopped %1") : qsTr("failed %1")).arg(ago) }
        if (st === "start_failed") return { color: Ui.warn, lamp: "error", text: qsTr("couldn't start, retrying") }
        if (st === "skipped") return { color: Ui.muted, lamp: "stopped", text: qsTr("skipped %1").arg(ago) }
        return null
    }

    Rectangle {
        anchors.fill: parent
        anchors.topMargin: 2
        anchors.bottomMargin: 2
        radius: Math.max(Ui.smallRadius, 7)
        color: row.selected ? Ui.selection : hover.hovered || row.current ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
        border.color: row.current && !row.selected ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.4) : "transparent"
        Behavior on color { ColorAnimation { duration: Ui.fast } }
        Rectangle { // the selected row's mark
            width: 3; radius: 1.5; x: 1
            height: row.selected ? 26 : 0
            anchors.verticalCenter: parent.verticalCenter
            color: Ui.accent
            Behavior on height { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutBack } }
        }
    }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: row.clicked() }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 10
        spacing: 11
        MiniSwitch {
            small: true
            checked: !!row.a.enabled
            tip: checked ? qsTr("On: pause it") : qsTr("Paused: turn it on")
            onToggled: (on) => row.toggled(on)
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Item { // the name, and a bot after it for one an agent made
                    Layout.fillWidth: true
                    implicitHeight: nameText.implicitHeight
                    Text {
                        id: nameText
                        width: Math.min(implicitWidth, parent.width - (bot.visible ? 18 : 0) - (askTools.visible ? 18 : 0))
                        textFormat: Text.PlainText
                        text: row.a.name || ""
                        color: row.a.enabled ? Ui.strong : Ui.text
                        font.pixelSize: Ui.fontBody
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }
                    Icon {
                        id: bot
                        x: nameText.width + 5
                        anchors.verticalCenter: nameText.verticalCenter
                        visible: row.agentMade
                        name: "bot"
                        size: 13
                        color: Ui.agent
                        HoverHandler { id: botHover }
                        ToolTip {
                            id: botTip
                            visible: botHover.hovered
                            delay: 300
                            text: row.a.approved_at ? qsTr("Created by the coordinator, approved by you on %1").arg(new Date(row.a.approved_at).toLocaleDateString(Qt.locale(), Locale.ShortFormat))
                                                    : qsTr("Created by the coordinator, approved by you")
                            contentItem: Text { text: botTip.text; textFormat: Text.PlainText; font: botTip.font; wrapMode: Text.Wrap; color: Ui.strong }
                        }
                    }
                    Icon { // its runs may use connected tools set to Ask without asking
                        id: askTools
                        x: nameText.width + 5 + (bot.visible ? 18 : 0)
                        anchors.verticalCenter: nameText.verticalCenter
                        visible: !!row.a.allow_mcp_ask
                        name: "plug"
                        size: 13
                        color: Ui.warn
                        HoverHandler { id: askHover }
                        ToolTip {
                            id: askTip
                            visible: askHover.hovered
                            delay: 300
                            text: qsTr("May use 'Ask' tools without asking while it runs")
                            contentItem: Text { text: askTip.text; textFormat: Text.PlainText; font: askTip.font; wrapMode: Text.Wrap; color: Ui.strong }
                        }
                    }
                }
                StatusLamp { visible: row.running; status: "running"; Layout.preferredWidth: 10 }
                Text {
                    objectName: "automationNext"
                    textFormat: Text.PlainText
                    text: row.running ? qsTr("Running now")
                        : !row.a.enabled ? qsTr("Paused")
                        : row.a.next && row.a.next.length ? schedule.nextText(row.a.next[0], row.now)
                        : qsTr("Not scheduled")
                    color: row.running ? Ui.accent : Ui.muted
                    font.pixelSize: Ui.fontSmall
                    font.weight: row.running ? Font.DemiBold : Font.Normal
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: row.a.once_at > 0 || row.a.cron ? schedule.describe(row.a.cron || "", row.a.once_at || 0, row.a.tz || backend.serverTz) : (row.a.describe || "")
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                    elide: Text.ElideRight
                }
                StatusLamp { visible: !!row.lastLook && !row.running; status: row.lastLook ? row.lastLook.lamp : "idle"; scale: 0.8 }
                Text {
                    visible: !!row.lastLook && !row.running
                    textFormat: Text.PlainText
                    text: row.lastLook ? row.lastLook.text : ""
                    color: row.lastLook ? row.lastLook.color : Ui.muted
                    font.pixelSize: Ui.fontSmall
                    // under the hovered Run now button
                    opacity: hover.hovered && !row.running ? 0 : 1
                    Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                }
            }
        }
    }
    IconButton { // Run now, on hover
        anchors.right: parent.right
        anchors.rightMargin: 8
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 6
        implicitWidth: 26; implicitHeight: 24
        icon: "play"
        iconSize: 14
        tint: Ui.accent
        tip: qsTr("Run now")
        opacity: hover.hovered && !row.running ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: Ui.fast } }
        onClicked: row.runNow()
    }
}
