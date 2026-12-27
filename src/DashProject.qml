import QtQuick
import Switchboard
import QtQuick.Layouts

// A project on the Dashboard: its top pieces of work, those that need the user first, and how
// many more it has. A quiet one is a line that says since when.
Rectangle {
    id: dp
    objectName: "dashProject"
    required property var project // GET /work's
    property string name: ""
    property var now: Date.now()
    readonly property var rows: project.rows || []
    readonly property bool quiet: rows.length === 0 && !project.error
    signal openProject()
    signal openRow(var row)
    signal openPull(var pr)
    signal openInboxAt(string id)
    signal answered()
    signal linkActivated(string link)

    function since(ms) {
        if (!ms) return qsTr("Nothing yet")
        const day = (t) => { const d = new Date(t); d.setHours(0, 0, 0, 0); return d.getTime() }
        const days = Math.round((day(now) - day(ms)) / 86400000)
        return days <= 0 ? qsTr("Quiet since %1").arg(Qt.formatTime(new Date(ms), "HH:mm")) : days === 1 ? qsTr("Nothing since yesterday")
             : qsTr("Nothing since %1").arg(new Date(ms).toLocaleDateString(Qt.locale(), days < 7 ? "dddd" : "d MMMM"))
    }
    Layout.fillWidth: true
    implicitHeight: col.implicitHeight + (quiet ? 0 : 16)
    radius: Ui.cardCorner
    color: Ui.surface
    border.color: Ui.line

    ColumnLayout {
        id: col
        x: 8; y: dp.quiet ? 0 : 8
        width: parent.width - 16
        spacing: 2
        GlanceRow {
            objectName: "dashProjectHead"
            implicitHeight: 40
            accessibleName: dp.name + (dp.quiet ? ", " + dp.since(dp.project.updated) : "")
            onTapped: dp.openProject()
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: dp.name
                color: Ui.strong
                font.pixelSize: dp.quiet ? Ui.fontBody : Ui.fontLarge; font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            Text {
                visible: dp.quiet
                textFormat: Text.PlainText
                text: dp.quiet ? dp.since(dp.project.updated) : ""
                color: Ui.muted; font.pixelSize: Ui.fontBody
            }
            Icon { name: "chevron-right"; size: 14; color: Ui.muted; mirror: Qt.application.layoutDirection === Qt.RightToLeft }
        }
        RowLayout {
            objectName: "dashProjectError"
            visible: !!dp.project.error
            Layout.fillWidth: true
            Layout.margins: 8
            spacing: 10
            Icon { name: "circle-alert"; size: 16; color: Ui.bad }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: qsTr("Its work couldn't be read: %1").arg(dp.project.error || "")
                color: Ui.text; font.pixelSize: Ui.fontBody
                wrapMode: Text.Wrap
            }
            PrimaryButton { quiet: true; implicitHeight: 30; text: qsTr("Try again"); onClicked: backend.loadWorkAll() }
        }
        Repeater {
            model: KeyedModel { key: "kind,id"; rows: dp.rows }
            delegate: DashRow {
                required property var modelData
                row: modelData
                now: dp.now
                projectId: dp.project.project_id
                onOpened: dp.openRow(row)
                onOpenPull: (pr) => dp.openPull(pr)
                onOpenInboxAt: (id) => dp.openInboxAt(id)
                onAnswered: dp.answered()
                onLinkActivated: (link) => dp.linkActivated(link)
            }
        }
        GlanceRow {
            objectName: "dashMore"
            visible: (dp.project.more || 0) > 0
            implicitHeight: 34
            onTapped: dp.openProject()
            Item { Layout.preferredWidth: 18 }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: qsTr("%1 more").arg(dp.project.more || 0)
                color: Ui.muted; font.pixelSize: Ui.fontBody
            }
        }
    }
}
