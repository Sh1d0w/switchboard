import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// An agent proposes a new bootstrap script. It runs as root when the image is built and can
// read the project's build secrets, so nothing is saved until the user has read the change
// (a diff against the current script, or the whole script) and approved it. Approving saves it
// and rebuilds the image; the agent hears how the build went.
Rectangle {
    id: card
    property var meta: ({})
    property bool pending: false
    property string status: "pending"
    property bool expanded: false
    property bool whole: false // the whole new script instead of the diff
    property bool seenAll: false
    onExpandedChanged: if (expanded) seenAll = true
    // longScript: more lines than show folded (counted on the diff, whichever view is shown)
    readonly property int foldLines: 12
    readonly property bool longScript: diffLines.length > foldLines
    readonly property bool read: !longScript || seenAll
    readonly property var diffLines: (meta.diff || "").replace(/\n$/, "").split("\n")
    readonly property var secrets: meta.build_secrets || []
    readonly property string verb: meta.op === "clear" ? qsTr("The agent wants to remove the bootstrap script")
                                  : meta.op === "create" ? qsTr("The agent wants to set the bootstrap script")
                                  : qsTr("The agent wants to change the bootstrap script")
    // the diff's lines, each with its kind: + added, - removed, @ a hunk, " " context
    readonly property var lines: {
        const src = whole ? (meta.script || "") : (meta.diff || "")
        const out = []
        for (const l of src.replace(/\n$/, "").split("\n")) {
            if (whole) out.push({ k: " ", t: l })
            else out.push({ k: l.charAt(0) === "@" ? "@" : l.charAt(0), t: l.charAt(0) === "@" ? l : l.slice(1) })
        }
        return out
    }
    readonly property int added: diffLines.filter(l => l.charAt(0) === "+").length
    readonly property int removed: diffLines.filter(l => l.charAt(0) === "-").length
    implicitHeight: col.implicitHeight + 28
    radius: Math.max(Ui.radius, 12)
    color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, pending ? 0.08 : 0.035)
    border.color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, pending ? 0.5 : 0.2)
    Behavior on color { ColorAnimation { duration: Ui.normal } }
    Behavior on border.color { ColorAnimation { duration: Ui.normal } }

    ColumnLayout {
        id: col
        x: 16; y: 14
        width: parent.width - 32
        spacing: 9
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Icon { name: "package"; size: 15; color: Ui.warn }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: card.verb
                color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            Text { // +3 −1
                visible: card.meta.op !== "clear" && !!card.meta.diff
                textFormat: Text.StyledText
                text: "<font color='%1'>+%2</font>  <font color='%3'>−%4</font>".arg(Ui.ok).arg(card.added).arg(Ui.bad).arg(card.removed)
                font.pixelSize: Ui.fontSmall; font.family: Ui.mono
            }
            Segmented {
                visible: card.meta.op !== "clear" && !!card.meta.diff
                small: true
                cellMin: 92
                options: [{ key: "diff", label: qsTr("Changes") }, { key: "whole", label: qsTr("Whole script") }]
                current: card.whole ? "whole" : "diff"
                onPicked: k => card.whole = k === "whole"
            }
        }
        Text {
            visible: !!card.meta.reason
            Layout.fillWidth: true
            textFormat: Text.PlainText // agent-written
            text: card.meta.reason || ""
            color: Ui.text
            font.pixelSize: Ui.fontSmall + 1
            wrapMode: Text.Wrap
        }
        // the change, folded to a few lines until opened
        Rectangle {
            id: box
            visible: card.lines.length > 0 && !(card.lines.length === 1 && card.lines[0].t === "")
            Layout.fillWidth: true
            readonly property bool tall: card.lines.length > card.foldLines
            // (room below the lines for the Read all / Fold pill: it never covers the script's end)
            implicitHeight: body.implicitHeight + 16 + (tall ? 36 : 0)
            radius: Math.max(Ui.smallRadius, 8)
            color: Ui.sidebar
            border.color: Ui.line
            clip: true
            Behavior on implicitHeight { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } }
            Column {
                id: body
                x: 1; y: 8
                width: parent.width - 2
                Repeater { // folded: only the lines that show (a long script is thousands)
                    model: card.expanded ? card.lines : card.lines.slice(0, card.foldLines)
                    Rectangle {
                        required property var modelData
                        width: body.width
                        height: line.implicitHeight + 2
                        color: modelData.k === "+" ? Qt.rgba(Ui.ok.r, Ui.ok.g, Ui.ok.b, 0.12)
                             : modelData.k === "-" ? Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.12) : "transparent"
                        Text {
                            id: line
                            x: 10
                            width: parent.width - 20
                            anchors.verticalCenter: parent.verticalCenter
                            textFormat: Text.PlainText // agent-written
                            text: (modelData.k === "@" ? "" : (card.whole ? "" : modelData.k + " ")) + modelData.t
                            wrapMode: Text.WrapAnywhere
                            color: modelData.k === "@" ? Ui.muted : modelData.k === "+" ? Ui.ok : modelData.k === "-" ? Ui.bad : Ui.text
                            font.family: Ui.mono
                            font.pixelSize: Ui.fontSmall + 1
                        }
                    }
                }
            }
            Rectangle { // fade into the fold
                visible: box.tall && !card.expanded
                anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                anchors.margins: 1
                height: 56
                gradient: Gradient {
                    GradientStop { position: 0; color: Qt.rgba(Ui.sidebar.r, Ui.sidebar.g, Ui.sidebar.b, 0) }
                    GradientStop { position: 1; color: Ui.sidebar }
                }
            }
            Rectangle {
                visible: box.tall
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 8
                width: moreRow.implicitWidth + 20; height: 24; radius: 12
                color: moreHover.hovered ? Ui.selection : Ui.surface
                border.color: Ui.line
                Behavior on color { ColorAnimation { duration: Ui.fast } }
                Row {
                    id: moreRow
                    anchors.centerIn: parent
                    spacing: 5
                    Icon { name: card.expanded ? "chevron-up" : "chevron-down"; size: 12; color: Ui.muted; anchors.verticalCenter: parent.verticalCenter }
                    Text { textFormat: Text.PlainText; text: card.expanded ? qsTr("Fold") : qsTr("Read all"); color: Ui.text; font.pixelSize: Ui.fontSmall }
                }
                HoverHandler { id: moreHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: card.expanded = !card.expanded }
                KeyPress { inset: false; corner: 12; onPressed: card.expanded = !card.expanded }
            }
        }
        // what the user still adds themselves (secrets, variables), in the agent's words
        Text {
            visible: !!card.meta.notes
            Layout.fillWidth: true
            textFormat: Text.PlainText
            text: qsTr("Notes: %1").arg(card.meta.notes || "")
            color: Ui.muted
            font.pixelSize: Ui.fontSmall + 1
            wrapMode: Text.Wrap
        }
        RowLayout {
            visible: card.pending && card.meta.op !== "clear"
            Layout.fillWidth: true
            spacing: 6
            Icon { name: "shield"; size: 13; color: Ui.warn; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: card.secrets.length > 0
                    ? qsTr("It runs as root when the image is built and can read the build secrets %1.").arg(card.secrets.join(", "))
                    : qsTr("It runs as root when the image is built; every new chat starts from that image.")
                color: Ui.muted; font.pixelSize: Ui.fontSmall
                wrapMode: Text.Wrap
            }
        }
        RowLayout {
            visible: card.pending
            spacing: 8
            PrimaryButton { // approving what was read: all of it
                text: card.meta.op === "clear" ? qsTr("Remove script") : qsTr("Save and rebuild"); icon: "check"
                enabled: card.read
                onClicked: backend.answer(card.meta.id, "approve")
            }
            PrimaryButton { text: qsTr("Decline"); quiet: true; onClicked: backend.answer(card.meta.id, "deny") }
            Text {
                visible: !card.read
                Layout.fillWidth: true
                Layout.leftMargin: 6
                textFormat: Text.PlainText
                text: qsTr("Read it all first (Read all).")
                color: Ui.muted; font.pixelSize: Ui.fontSmall
                wrapMode: Text.Wrap
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: !card.pending
            spacing: 6
            readonly property string outcome: card.meta.outcome || ""
            Icon {
                name: parent.outcome === "saved" || (card.status === "approved" && !parent.outcome) ? "check" : parent.outcome === "building" || parent.outcome === "saved_unbuilt" ? "clock" : parent.outcome === "replaced" ? "refresh-cw" : "x"
                size: 13
                color: parent.outcome === "saved" || (card.status === "approved" && !parent.outcome) ? Ui.ok : parent.outcome === "building" || parent.outcome === "saved_unbuilt" ? Ui.warn : ["stale", "failed", "build_failed"].includes(parent.outcome) ? Ui.bad : Ui.muted
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: 2
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                readonly property string outcome: parent.outcome
                text: outcome === "building" ? qsTr("Approved · building the image; it's saved once it builds")
                    : outcome === "saved" ? qsTr("Saved · the image is built")
                    : outcome === "saved_unbuilt" ? qsTr("Saved · not built yet: no machine is online") // (built when one is)
                    : outcome === "build_failed" ? qsTr("Not saved: the image didn't build (the agent has the log)")
                    : outcome === "interrupted" ? qsTr("Not saved: the server stopped before the image was built")
                    : outcome === "stale" ? qsTr("Not saved: the script changed after the agent proposed this")
                    : outcome === "failed" ? qsTr("Not saved: %1").arg(card.meta.message || "")
                    : outcome === "replaced" ? qsTr("Replaced by a newer proposal")
                    : card.status === "approved" ? qsTr("Saved") : card.status === "declined" ? qsTr("Declined") : qsTr("Answered")
                color: outcome === "saved" || (card.status === "approved" && !outcome) ? Ui.ok : Ui.muted
                font.pixelSize: Ui.fontSmall + 1
            }
        }
    }
}
