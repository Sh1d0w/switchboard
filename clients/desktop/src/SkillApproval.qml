import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// An agent asks to save a project skill. Agents follow skills like the user's own words, so
// nothing is saved until the user has read it here and approved.
Rectangle {
    id: card
    property var meta: ({})
    property bool pending: false
    property string status: "pending"
    property bool expanded: false
    property bool seenAll: false // opened once: all of the instructions were shown
    onExpandedChanged: if (expanded) seenAll = true
    readonly property bool read: !bodyBox.tall || seenAll
    readonly property string verb: meta.exists ? qsTr("The agent wants to change a skill")
                                  : meta.overrides ? qsTr("The agent wants to replace a built-in skill")
                                  : qsTr("The agent wants to add a skill")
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
            spacing: 8
            Icon { name: "wand-sparkles"; size: 15; color: Ui.warn }
            Text {
                textFormat: Text.PlainText
                text: card.verb
                color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            SkillChip { name: card.meta.name || ""; prefix: "" }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText // agent-written
                text: card.meta.description || ""
                color: Ui.text
                font.pixelSize: Ui.fontSmall + 1
                wrapMode: Text.Wrap
            }
        }
        Text {
            visible: !!card.meta.arguments
            textFormat: Text.PlainText
            text: qsTr("Arguments: %1").arg(card.meta.arguments || "")
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
            Layout.fillWidth: true
            elide: Text.ElideRight
        }
        // the instructions, folded to a few lines until opened
        Rectangle {
            Layout.fillWidth: true
            id: bodyBox
            readonly property real full: bodyText.implicitHeight + 20
            readonly property bool tall: full > 168
            implicitHeight: card.expanded || !tall ? full : 168
            radius: Math.max(Ui.smallRadius, 8)
            color: Ui.sidebar
            border.color: Ui.line
            clip: true
            Behavior on implicitHeight { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } }
            TextEdit {
                id: bodyText
                x: 12; y: 10
                width: parent.width - 24
                textFormat: TextEdit.PlainText // agent-written
                text: card.meta.body || ""
                readOnly: true
                selectByMouse: true
                selectionColor: Ui.selection
                wrapMode: TextEdit.Wrap
                color: Ui.text
                font.family: Ui.mono
                font.pixelSize: Ui.fontSmall + 1
            }
            Rectangle { // fade into the fold
                visible: parent.tall && !card.expanded
                anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                anchors.margins: 1
                height: 56
                gradient: Gradient {
                    GradientStop { position: 0; color: Qt.rgba(Ui.sidebar.r, Ui.sidebar.g, Ui.sidebar.b, 0) }
                    GradientStop { position: 1; color: Ui.sidebar }
                }
            }
            Rectangle {
                visible: parent.tall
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
            }
        }
        RowLayout {
            visible: card.pending
            spacing: 8
            PrimaryButton { // approving what was read: all of it
                text: qsTr("Save skill"); icon: "check"
                enabled: card.read
                onClicked: backend.answer(card.meta.id, "approve")
            }
            PrimaryButton { text: qsTr("Decline"); quiet: true; onClicked: backend.answer(card.meta.id, "deny") }
            Text {
                Layout.fillWidth: true
                Layout.leftMargin: 6
                textFormat: Text.PlainText
                text: card.read ? qsTr("Agents follow skills like your own instructions.") : qsTr("Read it all first (Read all): agents follow skills like your own instructions.")
                color: Ui.muted; font.pixelSize: Ui.fontSmall
                wrapMode: Text.Wrap
            }
        }
        Row {
            visible: !card.pending
            spacing: 6
            Icon {
                name: card.status === "approved" ? "check" : card.status === "declined" ? "x" : "circle-dot"
                size: 13
                color: card.status === "approved" ? Ui.ok : Ui.muted
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                textFormat: Text.PlainText
                text: card.status === "approved" ? qsTr("Saved") : card.status === "declined" ? qsTr("Declined") : qsTr("Answered")
                color: card.status === "approved" ? Ui.ok : Ui.muted
                font.pixelSize: Ui.fontSmall + 1
            }
        }
    }
}
