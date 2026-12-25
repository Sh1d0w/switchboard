import QtQuick
import QtQuick.Layouts
import Switchboard

// The end of a file's diff: comments whose code changed or went (the branch moved on), folded
// under one header. Each shows the code it was about.
Column {
    id: os
    property var comments: [] // ids
    property string fileKey: ""
    readonly property bool open: (Review.rev, !!Review.outdatedOpen[fileKey])
    visible: comments.length > 0
    topPadding: 10
    bottomPadding: 10
    spacing: 4

    Rectangle {
        x: 12
        width: parent.width - 24
        height: 34
        radius: Math.max(Ui.smallRadius, 6)
        color: hh.hovered ? Ui.lit : Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.08)
        border.color: Ui.line
        activeFocusOnTab: true
        Behavior on color { ColorAnimation { duration: Ui.fast } }
        Rectangle { anchors.fill: parent; anchors.margins: -2; radius: parent.radius + 2; color: "transparent"; border.width: 2; border.color: Ui.accent; visible: parent.activeFocus && Ui.showsFocus }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            spacing: 8
            Icon {
                name: "chevron-right"; size: 14; color: Ui.muted
                rotation: os.open ? 90 : 0
                Behavior on rotation { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
            }
            Icon { name: "history"; size: 14; color: Ui.muted }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: os.comments.length === 1 ? qsTr("1 outdated comment") : qsTr("%1 outdated comments").arg(os.comments.length)
                color: Ui.text
                font.pixelSize: Ui.fontBody
                font.weight: Font.DemiBold
            }
            Text {
                textFormat: Text.PlainText
                text: qsTr("the code changed since")
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
            }
        }
        HoverHandler { id: hh; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: Review.setOutdatedOpen(os.fileKey, !os.open) }
        Keys.onPressed: (e) => {
            if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter || e.key === Qt.Key_Space) { Review.setOutdatedOpen(os.fileKey, !os.open); e.accepted = true }
        }
    }
    Repeater {
        model: KeyedModel { rows: os.open ? os.comments : [] }
        ReviewThread {
            required property var modelData
            width: os.width
            commentId: modelData
            showSnippet: true
        }
    }
}
