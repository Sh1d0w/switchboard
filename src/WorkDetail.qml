import QtQuick
import Switchboard
import QtQuick.Controls
import QtQuick.Layouts

// One piece of work in full: what came of it, its question, its proof, its requests, who checked
// it, the agent's report, its artifacts and what is new since the user last looked.
Item {
    id: wd
    objectName: "workDetail"
    required property var card
    property bool alone: false // (in the list's place: a way back to it)
    property double since: 0  // news after this event is new (the mark, as it was when the card was opened)
    property double sinceAt: 0
    property var now: Date.now()
    readonly property bool menuOpen: menu.menuOpen
    readonly property var fresh: card.news.filter(n => n.id > since)
    readonly property var news: fresh.length ? fresh.slice(0, 10) : card.news.slice(0, 5)
    readonly property var stateLook: ({ needs: { text: qsTr("Needs you"), icon: "circle-alert", tint: Ui.bad }, ready: { text: qsTr("Ready to merge"), icon: "git-merge", tint: Ui.ok },
                                        working: { text: qsTr("Working"), icon: "", tint: Ui.accentInk } })[card.group]
                                    || (card.group === "earlier" && card.status === "stopped" && card.outcome === "" ? { text: qsTr("Stopped"), icon: "", tint: Ui.muted } : null)
    readonly property string step: card.group === "working" && card.steps && card.steps.now ? card.steps.now : ""
    readonly property string cardId: card.id
    onCardIdChanged: flick.contentY = 0
    signal back()
    signal openChat()
    signal openPull(var pr)
    signal openMedia(int index)
    signal openInboxAt(string id)
    signal linkActivated(string link)

    component Label: Text {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        color: Ui.muted
        font.pixelSize: Ui.fontSmall; font.weight: Font.Medium
        elide: Text.ElideRight
    }
    component Box: Rectangle {
        default property alias rows: boxCol.data
        Layout.fillWidth: true
        implicitHeight: boxCol.implicitHeight + 8
        radius: Ui.rowCorner
        color: Ui.surface
        border.color: Ui.line
        Column { id: boxCol; anchors.left: parent.left; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; anchors.leftMargin: 4; anchors.rightMargin: 4 }
    }
    component Line: Rectangle {
        id: ln
        property string icon: ""
        property color tint: Ui.muted
        property string text: ""
        property string end: ""
        property bool clickable: false
        signal tapped()
        width: parent ? parent.width : 0
        height: 32
        radius: Ui.rowCorner
        color: clickable && lnHover.hovered ? Ui.selection : "transparent"
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 8; anchors.rightMargin: 8
            spacing: 9
            Icon { name: ln.icon; size: 14; color: ln.tint }
            Text { id: lnText; Layout.fillWidth: true; textFormat: Text.PlainText; text: ln.text; color: Ui.text; font.pixelSize: Ui.fontBody; elide: Text.ElideRight }
            Text { textFormat: Text.PlainText; text: ln.end; color: Ui.muted; font.pixelSize: Ui.fontSmall }
        }
        KeyPress { id: lnKey; enabled: ln.clickable; onPressed: ln.tapped() }
        HoverHandler { id: lnHover; cursorShape: ln.clickable ? Qt.PointingHandCursor : Qt.ArrowCursor }
        TapHandler { enabled: ln.clickable; gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: ln.tapped() }
        Tip.shown: (lnHover.hovered || lnKey.activeFocus && Ui.showsFocus) && lnText.truncated
        Tip.text: text
        Accessible.role: clickable ? Accessible.Button : Accessible.StaticText
        Accessible.name: text + (end ? ", " + end : "")
        Accessible.onPressAction: if (clickable) tapped()
    }

    RowLayout { // (it stays while the rest scrolls)
        id: head
        x: body.edge; y: 14
        width: body.width
        spacing: 8
        IconButton { objectName: "workBack"; Layout.leftMargin: -8; Layout.alignment: Qt.AlignTop; Layout.topMargin: 2; visible: wd.alone; icon: "arrow-left"; tip: qsTr("Back to the list"); onClicked: wd.back() }
        Text {
            objectName: "workDetailTitle"
            Layout.fillWidth: true
            textFormat: Text.PlainText
            text: wd.card.title
            color: Ui.strong; font.pixelSize: Ui.fontHead; font.weight: Font.DemiBold
            wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
        }
        PrimaryButton { objectName: "workOpenChat"; Layout.alignment: Qt.AlignTop; Layout.preferredHeight: 32; quiet: true; icon: "message-square"; text: qsTr("Open chat"); onClicked: wd.openChat() }
        RowMenu {
            id: menu
            objectName: "workDetailMenu"
            Layout.alignment: Qt.AlignTop
            Layout.topMargin: 2
            visible: backend.operatorSupported
            items: [{ key: "operator", icon: "headset", label: qsTr("Ask Operator about this chat") }]
            onPicked: backend.askOperatorAbout(wd.card.id)
        }
    }
    Flickable {
        id: flick
        objectName: "workDetailScroll"
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: head.bottom; anchors.bottom: parent.bottom
        enabled: !menu.menuOpen // (a tap in the menu would also reach what is under it)
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: width
        contentHeight: body.implicitHeight + 32
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded; width: 6 }
        readonly property Item focused: wd.visible ? Window.activeFocusItem : null
        onFocusedChanged: if (focused && Ui.within(body, focused)) Qt.callLater(bringIn)
        function bringIn() {
            if (!focused || !Ui.within(body, focused)) return
            const y = focused.mapToItem(contentItem, 0, 0).y
            if (y - 8 < contentY || focused.height > height) contentY = Math.max(0, y - 8)
            else if (y + focused.height + 8 > contentY + height) contentY = Math.min(contentHeight - height, y + focused.height + 8 - height)
        }
        ColumnLayout {
            id: body
            readonly property int edge: wd.width < 640 ? 20 : 32
            x: edge; y: 4
            width: Math.min(880, flick.width - 2 * edge)
            spacing: 22
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                Text {
                    objectName: "workDetailOutcome"
                    visible: text !== "" && text !== wd.card.error
                    Layout.fillWidth: true
                    textFormat: Text.PlainText // (agent-written)
                    text: wd.card.outcome
                    color: Ui.text; font.pixelSize: Ui.fontLarge
                    wrapMode: Text.Wrap
                }
                Flow {
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    spacing: 10
                    Chip { visible: !!wd.stateLook; text: wd.stateLook ? wd.stateLook.text : ""; icon: wd.stateLook ? wd.stateLook.icon : ""; tint: wd.stateLook ? wd.stateLook.tint : Ui.muted; ink: tint; filled: true }
                    Text {
                        height: 22
                        verticalAlignment: Text.AlignVCenter
                        textFormat: Text.PlainText
                        text: [(backend.models, backend.modelLabel(wd.card.model_id || "")), wd.card.started ? qsTr("started %1").arg(Ui.moment(wd.card.started, wd.now)) : "",
                               wd.card.steps ? qsTr("%1 of %2 steps").arg(wd.card.steps.done).arg(wd.card.steps.total) : ""].filter(x => x).join(" · ")
                        color: Ui.muted; font.pixelSize: Ui.fontSmall
                    }
                }
            }
            Repeater {
                model: KeyedModel { key: "id"; rows: wd.card.asks }
                delegate: Rectangle {
                    id: askBox
                    objectName: "workDetailAsk"
                    required property var modelData
                    readonly property bool question: modelData.kind === "question"
                    Layout.fillWidth: true
                    implicitHeight: (question ? askCard : other).implicitHeight + 28
                    radius: Ui.rowCorner
                    color: Ui.surface
                    border.color: Ui.line
                    AskCard {
                        id: askCard
                        visible: askBox.question
                        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 14
                        itemId: askBox.modelData.id
                        question: askBox.modelData.body
                        ask: askBox.modelData.ask || ({ kind: "text", options: [], allow_other: true })
                        onLinkActivated: (link) => wd.linkActivated(link)
                    }
                    RowLayout {
                        id: other
                        visible: !askBox.question
                        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 14
                        Icon { name: "shield-check"; size: 15; color: Ui.warn }
                        Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: Ui.inboxTitle(askBox.modelData); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold; wrapMode: Text.Wrap }
                        PrimaryButton { Layout.preferredHeight: 30; text: qsTr("Review"); onClicked: wd.openInboxAt(askBox.modelData.id) }
                    }
                }
            }
            ColumnLayout {
                objectName: "workProof"
                visible: wd.card.proof.length > 0
                Layout.fillWidth: true
                spacing: 8
                Label { visible: wd.card.proof_total > wd.card.proof.length; text: qsTr("Proof · the latest %1 of %2").arg(wd.card.proof.length).arg(wd.card.proof_total) }
                Flow { // the newest large, the second beside it, the others under them
                    id: proof
                    readonly property int count: wd.card.proof.length
                    readonly property int tall: Math.round(Math.min(290, width * (count > 1 ? 0.37 : 0.6)))
                    Layout.fillWidth: true
                    spacing: 12
                    Repeater {
                        model: wd.card.proof
                        delegate: WorkPic {
                            required property var modelData
                            required property int index
                            media: modelData
                            width: proof.count === 1 ? Math.min(proof.width, 480) : index === 0 ? Math.floor((proof.width - 12) * 0.61) : index === 1 ? Math.floor((proof.width - 12) * 0.39)
                                 : Math.floor((proof.width - 36) / 4)
                            height: index < 2 ? proof.tall : Math.round(width * 0.62)
                            onTapped: wd.openMedia(index)
                        }
                    }
                }
            }
            ColumnLayout {
                visible: wd.card.pulls.length > 0
                Layout.fillWidth: true
                spacing: 8
                Label { text: wd.card.pulls.length === 1 ? qsTr("Pull request") : qsTr("Pull requests") }
                Repeater {
                    model: wd.card.pulls
                    delegate: Rectangle {
                        id: prBox
                        objectName: "workDetailPull"
                        required property var modelData
                        readonly property var look: Ui.prLook(modelData.state, modelData.draft)
                        readonly property var glyph: modelData.state === "open" ? Ui.prGlyph(modelData) : null
                        Layout.fillWidth: true
                        implicitHeight: prCol.implicitHeight + 20
                        radius: Ui.rowCorner
                        color: prHover.hovered ? Ui.selection : Ui.surface
                        border.color: Ui.line
                        KeyPress { corner: prBox.radius; onPressed: wd.openPull(prBox.modelData) }
                        HoverHandler { id: prHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: wd.openPull(prBox.modelData) }
                        Accessible.role: Accessible.Button
                        Accessible.name: prBox.modelData.title + ", " + prBox.modelData.repo + " #" + prBox.modelData.number
                        Accessible.onPressAction: wd.openPull(prBox.modelData)
                        RowLayout {
                            id: prCol
                            anchors.left: parent.left; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                            anchors.leftMargin: 12; anchors.rightMargin: 10
                            spacing: 10
                            Icon { name: prBox.look.icon; size: 15; color: prBox.look.tint }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 3
                                Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: prBox.modelData.title || qsTr("Untitled request"); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.Medium; elide: Text.ElideRight }
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 5
                                    Text { Layout.fillWidth: true; Layout.maximumWidth: Math.ceil(implicitWidth); textFormat: Text.PlainText; text: prBox.modelData.repo + " #" + prBox.modelData.number; color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono; elide: Text.ElideRight }
                                    Icon { visible: !!prBox.glyph; name: prBox.glyph ? prBox.glyph.icon : ""; size: 12; color: prBox.glyph ? prBox.glyph.tint : Ui.muted }
                                    Text { visible: !!prBox.glyph; textFormat: Text.PlainText; text: prBox.glyph ? prBox.glyph.word : ""; color: prBox.glyph ? prBox.glyph.tint : Ui.muted; font.pixelSize: Ui.fontSmall }
                                    Item { Layout.fillWidth: true }
                                }
                            }
                            Tag { visible: !prBox.modelData.ready; text: prBox.look.text; tone: prBox.modelData.state === "open" ? Ui.muted : prBox.look.tint }
                            PrimaryButton { objectName: "workDetailReview"; visible: prBox.modelData.ready === true; Layout.preferredHeight: 32; text: qsTr("Review and merge"); onClicked: wd.openPull(prBox.modelData) }
                        }
                    }
                }
            }
            Flow {
                visible: wd.card.checked_by.length > 0
                Layout.fillWidth: true
                Layout.leftMargin: 4
                spacing: 24
                Repeater {
                    model: wd.card.checked_by
                    delegate: Item {
                        id: chk
                        required property var modelData
                        readonly property var look: Ui.workStageLook(modelData.state)
                        readonly property bool clickable: (modelData.thread_id || "") !== ""
                        objectName: "workCheck"
                        implicitWidth: chkRow.implicitWidth; implicitHeight: 24
                        Row {
                            id: chkRow
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 7
                            Icon {
                                objectName: "workCheckIcon"
                                anchors.verticalCenter: parent.verticalCenter
                                name: chk.look.icon; size: 15; color: chk.look.tint
                                RotationAnimation on rotation { running: chk.modelData.state === "running" && chk.visible; from: 0; to: 360; duration: 1100; loops: Animation.Infinite }
                                SequentialAnimation on opacity { running: chk.modelData.state === "waiting" && chk.visible; loops: Animation.Infinite; NumberAnimation { to: 0.45; duration: 1600; easing.type: Easing.InOutQuad } NumberAnimation { to: 1; duration: 1600; easing.type: Easing.InOutQuad } }
                            }
                            Text {
                                textFormat: Text.PlainText
                                text: (Ui.stageName(chk.modelData.stage) || chk.modelData.stage) + " " + Ui.workStage(chk.modelData.state)
                                color: chkHover.hovered && chk.clickable ? Ui.strong : Ui.text; font.pixelSize: Ui.fontBody
                            }
                        }
                        KeyPress { id: chkKey; inset: false; enabled: chk.clickable; onPressed: backend.selectThread(chk.modelData.thread_id) }
                        HoverHandler { id: chkHover; cursorShape: chk.clickable ? Qt.PointingHandCursor : Qt.ArrowCursor }
                        TapHandler { enabled: chk.clickable; onTapped: backend.selectThread(chk.modelData.thread_id) }
                        Tip.shown: (chkHover.hovered || chkKey.activeFocus && Ui.showsFocus) && !!modelData.detail
                        Tip.text: modelData.detail || ""
                    }
                }
            }
            ColumnLayout {
                visible: !!wd.card.report || (wd.card.error || "") !== "" || wd.step !== ""
                Layout.fillWidth: true
                spacing: 8
                Label { text: !wd.card.report && wd.card.group === "working" ? qsTr("Now") : wd.card.group === "working" || wd.card.group === "needs" ? qsTr("Result so far") : qsTr("What changed") }
                Text {
                    visible: (wd.card.error || "") !== ""
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: wd.card.error || ""
                    color: Ui.bad; font.pixelSize: Ui.fontBody
                    wrapMode: Text.Wrap
                }
                Text {
                    visible: !wd.card.report && text !== ""
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: wd.step
                    color: Ui.text; font.pixelSize: Ui.fontBody
                    wrapMode: Text.Wrap
                }
                TextEdit {
                    objectName: "workReport"
                    visible: !!wd.card.report
                    Layout.fillWidth: true
                    readOnly: true
                    selectByMouse: true
                    textFormat: TextEdit.RichText
                    wrapMode: TextEdit.Wrap
                    text: (theme.accent, markdown.revision, markdown.renderCached(wd.card.report || "", Ui.fontBody))
                    color: Ui.text
                    selectionColor: Ui.selection
                    onLinkActivated: (link) => wd.linkActivated(link)
                    LinkCursor {}
                }
                Text {
                    visible: wd.card.report_cut === true
                    textFormat: Text.PlainText
                    text: qsTr("The rest is in its chat")
                    color: moreHover.hovered ? Ui.strong : Ui.link; font.pixelSize: Ui.fontBody
                    KeyPress { inset: false; onPressed: wd.openChat() }
                    HoverHandler { id: moreHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: wd.openChat() }
                }
            }
            ColumnLayout {
                visible: wd.card.artifacts.length > 0
                Layout.fillWidth: true
                spacing: 8
                Label { text: wd.card.artifacts.length === 1 ? qsTr("Artifact") : qsTr("Artifacts") }
                Box {
                    Repeater {
                        model: wd.card.artifacts
                        delegate: Line {
                            required property var modelData
                            objectName: "workDetailArtifact"
                            icon: Ui.artifactIcon(modelData.kind); tint: Ui.accentInk
                            text: modelData.title
                            end: ((modelData.version || 1) > 1 ? qsTr("v%1 · ").arg(modelData.version) : "") + schedule.ago(modelData.updated || 0, wd.now)
                            clickable: true
                            onTapped: backend.openArtifact(modelData.id, 0, false, true)
                        }
                    }
                }
            }
            ColumnLayout {
                visible: wd.news.length > 0
                Layout.fillWidth: true
                spacing: 8
                Label { objectName: "workNewsTitle"; text: !wd.fresh.length ? qsTr("Latest") : wd.sinceAt > 0 ? qsTr("New since %1").arg(Ui.moment(wd.sinceAt, wd.now)) : qsTr("New") }
                Box {
                    Repeater {
                        model: wd.news
                        delegate: Line {
                            required property var modelData
                            readonly property var look: Ui.workNewsLook(modelData)
                            objectName: "workNews"
                            icon: look.icon; tint: look.tint
                            text: modelData.text
                            end: schedule.ago(modelData.ts, wd.now)
                        }
                    }
                }
            }
        }
    }
}
