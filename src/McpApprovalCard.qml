import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A connected tool's call set to Ask: the server, the tool and the exact arguments it will
// run with (all plain text: they're the agent's and the server's words). Approve runs
// exactly these; Approve and always allow also lets this tool run without asking in the
// project. Once answered it says how it ended.
Rectangle {
    id: card
    property var meta: ({})
    property bool pending: false
    property string status: "pending" // pending | approved | declined
    // in the inbox, the meta is the stored item: args as a JSON string
    readonly property var args: {
        const a = meta.args
        if (typeof a === "string") { try { return JSON.parse(a) } catch (e) { return ({}) } }
        return a || ({})
    }
    readonly property var keys: Object.keys(args)
    // the names' column: as wide as the longest name (at most 150)
    TextMetrics { id: keyMetrics; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono; text: card.keys.reduce((a, k) => k.length > a.length ? k : a, "") }
    readonly property real keyW: Math.min(150, Math.max(50, keyMetrics.advanceWidth + 4))
    readonly property string server: meta.server_name || qsTr("A connected tool")
    readonly property bool destructive: meta.destructive === true || meta.destructive === "1"
    readonly property string outcome: meta.outcome || ""
    readonly property color tint: destructive ? Ui.bad : Ui.warn
    readonly property var automation: meta.automation || null

    implicitHeight: col.implicitHeight + 28
    radius: Math.max(Ui.radius, 12)
    color: Qt.rgba(tint.r, tint.g, tint.b, pending ? 0.08 : 0.035)
    border.color: Qt.rgba(tint.r, tint.g, tint.b, pending ? 0.55 : 0.2)
    Behavior on color { ColorAnimation { duration: Ui.normal } }
    Behavior on border.color { ColorAnimation { duration: Ui.normal } }

    // a slow breath on the border while it waits for you
    Rectangle {
        anchors.fill: parent
        radius: parent.radius
        color: "transparent"
        border.width: 1.5
        border.color: card.tint
        opacity: 0
        visible: card.pending
        SequentialAnimation on opacity {
            running: card.pending
            loops: Animation.Infinite
            NumberAnimation { to: 0.45; duration: 1400; easing.type: Easing.InOutSine }
            NumberAnimation { to: 0; duration: 1400; easing.type: Easing.InOutSine }
        }
    }

    ColumnLayout {
        id: col
        x: 16; y: 14
        width: parent.width - 32
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Rectangle {
                implicitWidth: 30; implicitHeight: 30; radius: 9
                color: Qt.rgba(card.tint.r, card.tint.g, card.tint.b, 0.16)
                Icon { anchors.centerIn: parent; name: "plug"; size: 16; color: card.tint }
            }
            Column {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    width: parent.width
                    textFormat: Text.PlainText // the server's own words
                    text: qsTr("%1 wants to: %2").arg(card.server).arg(card.meta.title || card.meta.tool || "")
                    color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                }
                Text {
                    width: parent.width
                    textFormat: Text.PlainText
                    text: card.meta.tool || ""
                    color: Ui.secondary; font.pixelSize: Ui.fontSmall; font.family: Ui.mono
                    elide: Text.ElideRight
                }
            }
            Chip {
                visible: card.destructive
                text: qsTr("destructive")
                icon: "triangle-alert"
                tint: Ui.bad
            }
        }

        // the exact arguments, one row each; long values fold
        Rectangle {
            Layout.fillWidth: true
            visible: card.keys.length > 0
            implicitHeight: argCol.implicitHeight + 16
            radius: Math.max(Ui.smallRadius, 8)
            color: Ui.sidebar
            border.color: Ui.line
            ColumnLayout {
                id: argCol
                x: 12; y: 8
                width: parent.width - 24
                spacing: 6
                Repeater {
                    model: card.keys
                    delegate: RowLayout {
                        id: argRow
                        required property string modelData
                        required property int index
                        readonly property var raw: card.args[modelData]
                        readonly property string value: typeof raw === "string" ? raw : JSON.stringify(raw, null, 2)
                        readonly property int lines: value.split("\n").length
                        readonly property bool tall: lines > 3 || value.length > 240
                        property bool open: false
                        Layout.fillWidth: true
                        spacing: 12
                        Text {
                            Layout.preferredWidth: card.keyW
                            Layout.alignment: Qt.AlignTop
                            textFormat: Text.PlainText
                            text: argRow.modelData
                            color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono
                            elide: Text.ElideRight
                        }
                        Column {
                            Layout.fillWidth: true
                            spacing: 3
                            Text {
                                width: parent.width
                                textFormat: Text.PlainText // the agent's words, never rich text
                                text: argRow.open || !argRow.tall ? argRow.value : argRow.value.split("\n").slice(0, 2).join("\n").slice(0, 200) + "…"
                                color: Ui.text; font.pixelSize: Ui.fontSmall + 1
                                font.family: typeof argRow.raw === "string" ? Qt.application.font.family : Ui.mono
                                wrapMode: Text.Wrap
                            }
                            Text {
                                visible: argRow.tall
                                textFormat: Text.PlainText
                                text: argRow.open ? qsTr("Show less") : qsTr("%n lines, Show all", "", argRow.lines)
                                color: Ui.link; font.pixelSize: Ui.fontSmall
                                HoverHandler { cursorShape: Qt.PointingHandCursor }
                                TapHandler { onTapped: argRow.open = !argRow.open }
                                KeyPress { inset: false; onPressed: argRow.open = !argRow.open }
                            }
                        }
                    }
                }
            }
        }
        Text {
            visible: card.keys.length === 0
            textFormat: Text.PlainText
            text: qsTr("No arguments.")
            color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1
        }

        RowLayout {
            spacing: 6
            Icon { name: "shield-check"; size: 13; color: Ui.muted }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: qsTr("This runs with your %1 sign-in, with exactly these arguments.").arg(card.server)
                color: Ui.secondary; font.pixelSize: Ui.fontSmall
                wrapMode: Text.Wrap
            }
        }
        Text {
            visible: !!card.automation
            Layout.fillWidth: true
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: Ui.secondary; font.pixelSize: Ui.fontSmall
            text: card.automation ? qsTr("From the automation “%1”. Its runs wait for you on 'Ask' tools unless “May use 'Ask' tools without asking” is on in its settings.").arg(card.automation.name || "") : ""
        }

        RowLayout {
            visible: card.pending
            Layout.fillWidth: true
            spacing: 8
            PrimaryButton { text: qsTr("Decline"); quiet: true; onClicked: backend.answer(card.meta.id, "deny") }
            PrimaryButton { text: qsTr("Approve"); icon: "check"; tone: card.destructive ? Ui.bad : Ui.accent; onClicked: backend.answer(card.meta.id, "approve") }
            PrimaryButton {
                text: qsTr("Approve and always allow this tool")
                icon: "shield-check"
                quiet: true
                flat: true
                onClicked: backend.approveAlways(card.meta.id)
            }
        }

        // how it ended
        RowLayout {
            id: ended
            visible: !card.pending
            spacing: 6
            opacity: visible ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Ui.normal } }
            readonly property bool good: card.status === "approved" && (card.outcome === "done" || card.outcome === "")
            Icon {
                name: ended.good ? "circle-check" : card.outcome === "stale" ? "triangle-alert" : card.status === "approved" ? "circle-x" : "circle-x"
                size: 14
                color: ended.good ? Ui.ok : card.outcome === "failed" || card.outcome === "stale" ? Ui.warn : Ui.muted
            }
            Text {
                textFormat: Text.PlainText
                text: card.status === "declined" ? qsTr("Declined")
                    : card.outcome === "failed" ? qsTr("Approved, but it failed")
                    : card.outcome === "stale" ? qsTr("Not run: the tool or its server changed since")
                    : card.outcome === "done" ? qsTr("Approved · done")
                    : card.status === "approved" ? qsTr("Approved · running…") : qsTr("Answered")
                color: ended.good ? Ui.ok : Ui.muted
                font.pixelSize: Ui.fontSmall + 1
            }
        }
    }
}
