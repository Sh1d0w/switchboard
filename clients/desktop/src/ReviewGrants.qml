import QtQuick

// "Allow: push · open PR/MR" for a review or comment that asks for it, like the composer's:
// words alone never grant anything, a ticked chip does (for the turn the review starts).
Row {
    id: g
    property string text: ""
    spacing: 6
    visible: Review.mentionsGit(text) || Review.grantPush || Review.grantPR
    Text { textFormat: Text.PlainText; text: qsTr("Allow:"); color: Ui.muted; font.pixelSize: Ui.fontSmall; anchors.verticalCenter: parent.verticalCenter }
    Repeater {
        model: [{ k: "push", t: qsTr("push") }, { k: "pr", t: qsTr("open PR/MR") }]
        delegate: Chip {
            required property var modelData
            readonly property bool on: modelData.k === "push" ? Review.grantPush : Review.grantPR
            text: modelData.t
            icon: on ? "check" : ""
            filled: on
            tint: on ? Ui.ok : Ui.muted
            clickable: true
            implicitHeight: 22
            onClicked: {
                if (modelData.k === "push") Review.grantPush = !on
                else { Review.grantPR = !on; if (!on) Review.grantPush = true } // a PR needs a push
            }
        }
    }
}
