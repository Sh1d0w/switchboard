import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The top of the video viewer's list of changes: for a version made from notes, "What changed in
// version N" (the agent's line for each note: done, partly or not done, with a time in this
// version that seeks there), then the notes sent from here on this version, each send a collapsed
// row "Sent · N changes" that opens to read them. New notes queue under it.
Column {
    id: ch
    required property var viewer
    readonly property var man: viewer.man
    readonly property var changes: man && man.from_notes && man.changes ? man.changes : []
    readonly property var sent: viewer.sentGroups
    readonly property bool hasContent: changes.length > 0 || sent.length > 0
    spacing: 8
    bottomPadding: hasContent ? 8 : 0

    Rectangle { // what changed
        objectName: "videoWhatChanged"
        visible: ch.changes.length > 0
        width: ch.width
        implicitHeight: whatCol.implicitHeight + 20
        radius: Ui.cardRadiusFor(height)
        color: Qt.tint(Ui.raised, Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.06))
        border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.35)
        Column {
            id: whatCol
            x: 10; y: 10
            width: parent.width - 20
            spacing: 8
            Text {
                textFormat: Text.PlainText
                text: qsTr("What changed in version %1").arg(ch.viewer.ver)
                color: Ui.strong
                font.pixelSize: Ui.fontBody
                font.weight: Font.DemiBold
            }
            Text {
                visible: !!(ch.man && ch.man.summary)
                width: parent.width
                textFormat: Text.PlainText
                text: ch.man && ch.man.summary ? ch.man.summary : ""
                color: Ui.text
                font.pixelSize: Ui.fontSmall + 1
                wrapMode: Text.Wrap
            }
            Repeater {
                model: ch.changes
                RowLayout {
                    id: row
                    required property var modelData
                    objectName: "videoChangeRow"
                    width: whatCol.width
                    spacing: 8
                    readonly property string status: modelData.status || ""
                    Rectangle {
                        Layout.alignment: Qt.AlignTop
                        implicitWidth: 20; implicitHeight: 20; radius: 10
                        color: Ui.accentSoft
                        Text { anchors.centerIn: parent; textFormat: Text.PlainText; text: row.modelData.n || ""; color: Ui.accentInk; font.pixelSize: Ui.fontSmall; font.bold: true }
                    }
                    Icon {
                        Layout.alignment: Qt.AlignTop
                        Layout.topMargin: 3
                        name: row.status === "done" ? "check" : row.status === "partly" ? "circle-alert" : "x"
                        size: 14
                        color: row.status === "done" ? Ui.ok : row.status === "partly" ? Ui.ink(Ui.warn) : Ui.bad
                        Accessible.name: row.status === "done" ? qsTr("Done") : row.status === "partly" ? qsTr("Partly done") : qsTr("Not done")
                    }
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: row.modelData.text || ""
                        color: Ui.strong
                        font.pixelSize: Ui.fontSmall + 1
                        wrapMode: Text.Wrap
                    }
                    Rectangle { // where it is in this version: a button
                        visible: row.modelData.at !== null && row.modelData.at !== undefined
                        Layout.alignment: Qt.AlignTop
                        implicitWidth: atText.implicitWidth + 12
                        implicitHeight: atText.implicitHeight + 4
                        radius: 4
                        color: atHover.hovered ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.26) : Ui.accentSoft
                        Text { id: atText; anchors.centerIn: parent; textFormat: Text.PlainText; text: Ui.videoClock(row.modelData.at || 0); color: Ui.accentInk; font.family: Ui.mono; font.pixelSize: Ui.fontSmall }
                        function go() {
                            if (ch.viewer.stage.playing) ch.viewer.stage.player.pause()
                            ch.viewer.stage.seekTime(row.modelData.at)
                        }
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Go to this change, %1").arg(atText.text)
                        Accessible.onPressAction: go()
                        HoverHandler { id: atHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: parent.go() }
                        ToolTip.visible: atHover.hovered
                        ToolTip.text: qsTr("Go to this change")
                        ToolTip.delay: 400
                    }
                }
            }
        }
    }

    Repeater { // what was sent from here
        model: ch.sent
        Rectangle {
            id: group
            required property var modelData
            required property int index
            objectName: "videoSentGroup"
            property bool open: false
            Accessible.role: Accessible.Button
            Accessible.name: sentLine.text
            Accessible.description: open ? qsTr("Open: its notes show") : qsTr("Closed")
            Accessible.onPressAction: open = !open
            width: ch.width
            implicitHeight: sentCol.implicitHeight + 16
            radius: Ui.cardRadiusFor(height)
            color: "transparent"
            border.color: Ui.line
            Column {
                id: sentCol
                x: 10; y: 8
                width: parent.width - 20
                spacing: 8
                RowLayout {
                    width: parent.width
                    spacing: 8
                    Icon { name: "check"; size: 14; color: Ui.ok }
                    Text {
                        id: sentLine
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: qsTr("Sent · %n change(s)", "", (group.modelData.notes || []).length)
                              + (group.modelData.at ? " · " + Qt.formatDateTime(new Date(group.modelData.at), "d MMM, HH:mm") : "")
                        color: Ui.text
                        font.pixelSize: Ui.fontSmall + 1
                        elide: Text.ElideRight
                    }
                    Icon { name: group.open ? "chevron-up" : "chevron-down"; size: 14; color: Ui.muted }
                }
                Repeater {
                    model: group.open ? group.modelData.notes || [] : []
                    VideoNoteCard {
                        required property var modelData
                        required property int index
                        width: sentCol.width
                        note: modelData
                        number: index + 1
                        readOnly: true
                        aspect: ch.viewer.aspect
                        color: Ui.surface
                        onSeekRequested: {
                            if (ch.viewer.stage.playing) ch.viewer.stage.player.pause()
                            ch.viewer.stage.seekTime(modelData.at)
                        }
                    }
                }
            }
            TapHandler { // (the row's top: the notes inside take their own clicks)
                onTapped: (p) => { if (p.position.y < 34) group.open = !group.open }
            }
            HoverHandler { cursorShape: Qt.PointingHandCursor }
        }
    }
}
