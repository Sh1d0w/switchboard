import QtQuick
import Switchboard
import QtQuick.Controls
import QtQuick.Layouts

// A piece of work in the Work list (WorkPanel.qml): what came out of it, its question, its
// requests, artifacts, checks and latest pictures. A tap opens it.
Rectangle {
    id: wc
    objectName: "workCard"
    required property var card
    property var now: Date.now()
    readonly property var glyph: Ui.workGlyph(card)
    readonly property bool busy: card.group === "working"
    readonly property var steps: card.steps || null
    readonly property var ready: card.pulls.filter(p => p.ready)
    readonly property var asks: card.asks || []
    readonly property var pics: card.proof.slice(0, busy ? 1 : card.proof_total === 3 ? 3 : 2)
    signal opened()
    signal openPull(var pr)
    signal openMedia(int index)
    signal openInboxAt(string id)
    signal answered()

    implicitHeight: Math.max(col.implicitHeight, media.visible ? media.implicitHeight : 0) + 28
    radius: Math.max(Ui.smallRadius, 6)
    color: hover.hovered ? Qt.tint(Ui.surface, Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.35)) : Ui.surface
    border.color: card.group === "needs" ? Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.55) : Ui.line
    Behavior on color { ColorAnimation { duration: Ui.fast } }
    Accessible.role: Accessible.Button
    Accessible.name: card.title + (card.new ? ", " + Ui.workNew(card.new_kind) : "") + (card.outcome ? ", " + card.outcome : "")
    Accessible.focusable: true
    Accessible.onPressAction: opened()
    readonly property string rowId: card.id
    property alias rowKey: key
    KeyPress { id: key; corner: wc.radius; onPressed: wc.opened() }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    Tip.shown: (hover.hovered || key.activeFocus && Ui.showsFocus) && titleText.truncated
    Tip.text: card.title
    TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: wc.opened() }

    ColumnLayout {
        id: col
        anchors.left: parent.left; anchors.top: parent.top
        anchors.right: media.visible ? media.left : parent.right
        anchors.margins: 14
        spacing: 8
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Item {
                Layout.preferredWidth: 15; Layout.preferredHeight: 15
                StatusLamp { anchors.centerIn: parent; visible: wc.busy; status: "running" }
                Icon { anchors.centerIn: parent; visible: !wc.busy; name: wc.glyph.icon; size: 15; color: Ui.ink(wc.glyph.tint) }
            }
            Text {
                id: titleText
                Layout.fillWidth: true
                Layout.maximumWidth: Math.ceil(implicitWidth)
                textFormat: Text.PlainText
                text: wc.card.title
                color: Ui.strong
                font.pixelSize: Ui.fontBody; font.weight: wc.card.new ? Font.DemiBold : Font.Medium
                elide: Text.ElideRight
            }
            Chip { objectName: "workNewChip"; visible: wc.card.new; text: Ui.workNew(wc.card.new_kind); tint: Ui.accent; ink: Ui.accentInk; filled: true }
            Text {
                textFormat: Text.PlainText
                text: wc.busy && wc.steps ? qsTr("%1 of %2 steps").arg(wc.steps.done).arg(wc.steps.total) : schedule.ago(wc.card.updated || 0, wc.now)
                color: Ui.muted; font.pixelSize: Ui.fontSmall
            }
            Item { Layout.fillWidth: true }
        }
        RowLayout { // at work: how far, and the step
            visible: wc.busy && (!!wc.steps || Ui.workLine(wc.card) !== "")
            Layout.fillWidth: true
            spacing: 8
            Meter {
                visible: !!wc.steps
                Layout.preferredWidth: 64
                share: wc.steps ? wc.steps.done / Math.max(1, wc.steps.total) : 0
            }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: Ui.workLine(wc.card)
                color: Ui.text; font.pixelSize: Ui.fontBody
                elide: Text.ElideRight
            }
        }
        Text {
            visible: !wc.busy && text !== ""
            Layout.fillWidth: true
            textFormat: Text.PlainText // (agent-written)
            text: wc.card.outcome
            color: Ui.text; font.pixelSize: Ui.fontBody
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
        }
        Flow {
            id: facts
            readonly property var pulls: wc.card.pulls.filter(p => !p.ready).slice(0, 3)
            readonly property var checks: wc.busy ? [] : wc.card.checked_by.filter(s => ["passed", "failed", "running", "blocked"].includes(s.state))
            visible: pulls.length + checks.length + wc.card.artifacts.length > 0
            Layout.fillWidth: true
            spacing: 10
            Repeater {
                model: facts.pulls
                delegate: WorkPull { required property var modelData; pr: modelData; maxWidth: facts.width; onTapped: wc.openPull(pr) }
            }
            Repeater {
                model: facts.checks
                delegate: WorkFact {
                    required property var modelData
                    readonly property var look: Ui.stageLook(modelData.state)
                    icon: look.icon; tint: look.tint; maxWidth: facts.width
                    text: Ui.stageName(modelData.stage) + " " + Ui.workStage(modelData.state)
                }
            }
            Repeater {
                model: wc.card.artifacts.slice(0, 2)
                delegate: WorkFact {
                    required property var modelData
                    objectName: "workArtifact"
                    icon: Ui.artifactIcon(modelData.kind); tint: Ui.accent; maxWidth: Math.min(facts.width, 320)
                    text: modelData.title
                    clickable: true
                    onTapped: backend.openArtifact(modelData.id, 0, false, true)
                }
            }
            WorkFact { visible: wc.card.artifacts.length > 2; icon: "layers"; tint: Ui.muted; text: qsTr("%1 more").arg(wc.card.artifacts.length - 2) }
        }
        Repeater { // what it waits for: a pick answers, an approval is reviewed in Needs you
            model: KeyedModel { key: "id"; rows: wc.asks.slice(0, 2) }
            delegate: Rectangle {
                id: ask
                objectName: "workAsk"
                required property var modelData
                readonly property bool question: modelData.kind === "question"
                readonly property var a: modelData.ask || ({ kind: "text" })
                readonly property var picks: !question || a.network ? [] : a.kind === "confirm" ? [{ label: "Yes", shown: qsTr("Yes"), recommended: true }, { label: "No", shown: qsTr("No") }]
                                           : a.kind === "choice" && (a.options || []).length <= 3 ? a.options : []
                property string sent: "" // (the pick on its way)
                Timer { running: ask.sent !== ""; interval: 6000; onTriggered: ask.sent = "" } // (it didn't go through)
                Layout.fillWidth: true
                implicitHeight: askCol.implicitHeight + 20
                radius: Math.max(Ui.smallRadius, 4)
                color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.07)
                TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: ask.question ? wc.opened() : wc.openInboxAt(ask.modelData.id) } // (not the card's own tap)
                ColumnLayout {
                    id: askCol
                    anchors.left: parent.left; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 12; anchors.rightMargin: 12
                    spacing: 8
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: Ui.inboxTitle(ask.modelData)
                        color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                        wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 8
                        Repeater {
                            model: ask.picks
                            delegate: PrimaryButton {
                                id: pick
                                objectName: "workPick"
                                required property var modelData
                                required property int index
                                height: 30
                                quiet: ask.picks.some(o => o.recommended) ? !modelData.recommended : index > 0
                                text: modelData.shown || modelData.label
                                enabled: ask.sent === ""
                                busy: ask.sent === modelData.label
                                onClicked: { ask.sent = modelData.label; backend.answer(ask.modelData.id, modelData.label); wc.answered() }
                                Tip.shown: pointed && !!modelData.description
                                Tip.text: modelData.description || ""
                            }
                        }
                        PrimaryButton {
                            objectName: "workAnswer"
                            visible: !ask.question || !ask.picks.length || ask.a.allow_other !== false
                            height: 30
                            quiet: true; flat: ask.picks.length > 0
                            text: !ask.question ? qsTr("Review") : ask.picks.length ? qsTr("Something else…") : qsTr("Answer")
                            onClicked: ask.question ? wc.opened() : wc.openInboxAt(ask.modelData.id)
                        }
                    }
                }
            }
        }
        ColumnLayout { // ready to merge: a request a row
            visible: wc.ready.length > 0
            Layout.fillWidth: true
            spacing: 6
            Repeater {
                model: wc.ready
                delegate: WorkPull { required property var modelData; Layout.fillWidth: true; wide: true; pr: modelData; onTapped: wc.openPull(pr) }
            }
        }
    }

    Row {
        id: media
        anchors.right: parent.right; anchors.top: parent.top
        anchors.margins: 14
        visible: wc.pics.length > 0 && wc.width > 340
        spacing: 6
        readonly property int more: wc.busy ? 0 : wc.card.proof_total - wc.pics.length
        readonly property bool single: wc.pics.length === 1 && more <= 0 && !wc.busy
        Repeater {
            model: wc.pics
            delegate: WorkPic {
                required property var modelData
                required property int index
                media: modelData
                width: media.single && wc.width > 640 ? 150 : wc.width > 700 ? 112 : 84
                height: Math.round(width * 0.625)
                onTapped: wc.openMedia(index)
            }
        }
        Rectangle {
            objectName: "workMore"
            visible: media.more > 0
            width: 62; height: media.children[0] ? media.children[0].height : 70
            radius: Math.max(Ui.smallRadius, 4)
            color: moreHover.hovered ? Ui.raised : "transparent"
            border.color: Ui.line
            Column {
                anchors.centerIn: parent
                Text { anchors.horizontalCenter: parent.horizontalCenter; textFormat: Text.PlainText; text: "+" + media.more; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                Text { anchors.horizontalCenter: parent.horizontalCenter; textFormat: Text.PlainText; text: qsTr("more"); color: Ui.muted; font.pixelSize: Ui.fontSmall }
            }
            KeyPress { corner: parent.radius; onPressed: wc.opened() }
            HoverHandler { id: moreHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: wc.opened() }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("%1 more").arg(media.more)
        }
    }
}
