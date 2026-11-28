import QtQuick

// "Allow: push · open PR/MR" for a review, a comment or a reply that asks for it, like the
// composer's: words alone never grant anything, a ticked chip does (for the turn it starts).
// Each box has its own (key: "review", "composer:repo|path", "reply:<id>").
Row {
    id: g
    property string text: ""
    property string key: "review"
    readonly property var grant: (Review.rev, Review.grantOf(key))
    spacing: 6
    visible: Review.mentionsGit(text) || grant.push || grant.pr
    Text { textFormat: Text.PlainText; text: qsTr("Allow:"); color: Ui.muted; font.pixelSize: Ui.fontSmall; anchors.verticalCenter: parent.verticalCenter }
    Repeater {
        model: [{ k: "push", t: qsTr("push") }, { k: "pr", t: qsTr("open PR/MR") }]
        delegate: Chip {
            required property var modelData
            readonly property bool on: modelData.k === "push" ? g.grant.push : g.grant.pr
            text: modelData.t
            icon: on ? "check" : ""
            filled: on
            tint: on ? Ui.ok : Ui.muted
            clickable: true
            implicitHeight: 22
            onClicked: {
                if (modelData.k === "push") Review.setGrant(g.key, !on, on ? false : g.grant.pr) // no PR without a push
                else Review.setGrant(g.key, on ? g.grant.push : true, !on) // a PR needs a push
            }
        }
    }
}
