import QtQuick
import Switchboard
import QtQuick.Controls
import QtQuick.Layouts

// What a piece of work waits for, on its card: a pick answers; anything else opens (an approval
// always does, so the exact change is seen first). With inPlace, an answer in one's own words is
// written here too.
Rectangle {
    id: wa
    objectName: "workAsk"
    required property var item
    property bool inPlace: false
    property string note: ""
    readonly property bool question: item.kind === "question"
    readonly property string rowId: item.id
    property alias rowKey: key
    readonly property var a: item.ask || ({ kind: "text" })
    readonly property var picks: !question || a.network ? [] : a.kind === "confirm" ? [{ label: "Yes", shown: qsTr("Yes"), recommended: true }, { label: "No", shown: qsTr("No") }]
                               : a.kind === "choice" && (a.options || []).length <= 3 ? a.options : []
    property string sent: "" // (the pick on its way)
    property bool full: false
    signal opened()
    signal answered()
    signal noteTapped()
    signal linkActivated(string link)
    function open() { if (question && inPlace) { full = true; whole.item.write() } else opened() }
    Timer { running: wa.sent !== ""; interval: 6000; onTriggered: wa.sent = "" } // (it didn't go through)
    Layout.fillWidth: true
    implicitHeight: (full ? whole.implicitHeight : askCol.implicitHeight) + 20
    radius: Ui.rowCorner
    color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.07)
    TapHandler { enabled: !wa.full; gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: wa.open() } // (not the card's own tap)
    KeyPress { id: key; enabled: !wa.full; corner: wa.radius; onPressed: wa.open() }
    ColumnLayout {
        id: askCol
        visible: !wa.full
        anchors.left: parent.left; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: 12; anchors.rightMargin: 12
        spacing: 8
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: Ui.inboxTitle(wa.item)
                color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight
            }
            Text {
                visible: text !== ""
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: wa.note
                color: noteHover.hovered ? Ui.strong : Ui.muted; font.pixelSize: Ui.fontBody
                elide: Text.ElideRight
                HoverHandler { id: noteHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: wa.noteTapped() }
            }
        }
        Flow {
            Layout.fillWidth: true
            spacing: 8
            Repeater {
                model: wa.picks
                delegate: PrimaryButton {
                    objectName: "workPick"
                    required property var modelData
                    required property int index
                    height: 30
                    quiet: wa.picks.some(o => o.recommended) ? !modelData.recommended : index > 0
                    text: modelData.shown || modelData.label
                    enabled: wa.sent === ""
                    busy: wa.sent === modelData.label
                    onClicked: { wa.sent = modelData.label; backend.answer(wa.item.id, modelData.label); wa.answered() }
                    Tip.shown: pointed && !!modelData.description
                    Tip.text: modelData.description || ""
                }
            }
            PrimaryButton {
                objectName: "workAnswer"
                visible: !wa.question || !wa.picks.length || wa.a.allow_other !== false
                height: 30
                quiet: true; flat: wa.picks.length > 0
                text: !wa.question ? Ui.inboxLook(wa.item).action : wa.picks.length ? qsTr("Something else…") : qsTr("Answer")
                onClicked: wa.open()
            }
        }
    }
    Loader {
        id: whole
        active: wa.full
        anchors.left: parent.left; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: 12; anchors.rightMargin: 12
        sourceComponent: AskCard {
            objectName: "workAskWhole"
            itemId: wa.item.id
            question: wa.item.body
            ask: wa.a
            onSentChanged: if (sent) wa.answered()
            onLinkActivated: (link) => wa.linkActivated(link)
        }
    }
}
