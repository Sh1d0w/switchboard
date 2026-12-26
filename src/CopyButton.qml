import QtQuick
import QtQuick.Controls
import Switchboard

// Copies `text` to the clipboard, exactly. The copy icon turns into a check for a moment
// and says "Copied": beside the icon when labelled (code headers), else in a small pill
// that rises above the button (message hover buttons).
//   CopyButton { text: code; labelled: true }
//   CopyButton { text: url; labelled: true; word: qsTr("Copy link"); icon: "link" }
Item {
    id: btn
    property string text: ""
    property bool labelled: false
    property string word: qsTr("Copy")      // the label (labelled), and the tip's
    property string doneWord: qsTr("Copied")
    property string icon: "copy"
    property string tip: word
    property int iconSize: 14
    property color tint: Ui.muted
    property bool copied: false
    property int expires: 0                 // credentials only: the clipboard is cleared this long
                                            // after the copy, if nothing else was copied since
    readonly property bool hovered: hover.hovered

    // labelled, it is as wide as its longer label, so "Copied" doesn't nudge the header
    implicitWidth: labelled ? iconSize + 6 + Math.max(copyMetrics.advanceWidth, copiedMetrics.advanceWidth) + 16 : 26
    implicitHeight: 26

    function copy() {
        clipboard.copy(btn.text)
        btn.copied = true
        reset.restart()
        // (the text copied now is kept by the clipboard object, with its timer: this button's
        //  text is cleared with the pane long before, and a list row can go first)
        if (btn.expires > 0)
            clipboard.expireIn(btn.text, btn.expires)
    }
    Timer { id: reset; interval: 1500; onTriggered: btn.copied = false }
    TextMetrics { id: copyMetrics; font.pixelSize: Ui.fontSmall; text: btn.word }
    TextMetrics { id: copiedMetrics; font.pixelSize: Ui.fontSmall; text: btn.doneWord }

    Rectangle {
        anchors.fill: parent
        radius: Ui.rowCorner
        color: hover.hovered ? Ui.lit : "transparent"
        Behavior on color { ColorAnimation { duration: Ui.fast } }
    }
    Row {
        anchors.centerIn: parent
        spacing: 6
        Item {
            anchors.verticalCenter: parent.verticalCenter
            width: btn.iconSize
            height: btn.iconSize
            Icon {
                anchors.centerIn: parent
                name: btn.icon
                size: btn.iconSize
                color: hover.hovered ? Ui.strong : btn.tint
                opacity: btn.copied ? 0 : 1
                scale: btn.copied ? 0.4 : 1
                Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                Behavior on scale { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
            }
            Icon {
                anchors.centerIn: parent
                name: "check"
                size: btn.iconSize
                color: Ui.ok
                opacity: btn.copied ? 1 : 0
                scale: btn.copied ? 1 : 0.4
                Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                Behavior on scale { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutBack } }
            }
        }
        Text {
            visible: btn.labelled
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: btn.copied ? btn.doneWord : btn.word
            color: btn.copied ? Ui.ok : hover.hovered ? Ui.strong : btn.tint
            font.pixelSize: Ui.fontSmall
            Behavior on color { ColorAnimation { duration: Ui.fast } }
        }
    }

    // unlabelled: "Copied" rises above the button and fades
    Rectangle {
        visible: !btn.labelled && opacity > 0
        opacity: btn.copied ? 1 : 0
        anchors.horizontalCenter: parent.horizontalCenter
        y: btn.copied ? -height - 4 : -height + 4
        width: pillText.implicitWidth + 16
        height: 22
        radius: height / 2
        color: Ui.raised
        border.color: Ui.line
        Behavior on opacity { NumberAnimation { duration: Ui.normal } }
        Behavior on y { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        Text {
            id: pillText
            anchors.centerIn: parent
            textFormat: Text.PlainText
            text: btn.doneWord
            color: Ui.ok
            font.pixelSize: Ui.fontSmall
        }
    }

    function press(e) { if (!e.isAutoRepeat) btn.copy() }
    activeFocusOnTab: Ui.modals > 0 || activeFocus
    Keys.onReturnPressed: (e) => press(e)
    Keys.onEnterPressed: (e) => press(e)
    Keys.onSpacePressed: (e) => press(e)
    FocusRing { inset: true }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: btn.copy() }
    Accessible.role: Accessible.Button
    Accessible.name: btn.copied ? btn.doneWord : btn.word
    Accessible.onPressAction: btn.copy()
    Tip.shown: (hover.hovered || btn.activeFocus && Ui.showsFocus) && !btn.copied && !btn.labelled && btn.tip !== ""
    Tip.text: btn.tip
}
