import QtQuick
import Switchboard
import QtQuick.Controls
import QtQuick.Layouts

// One piece of work in full: its question, what is new since the user last looked, the agent's
// report, its proof, requests, artifacts and who checked it.
Item {
    id: wd
    objectName: "workDetail"
    required property var card
    property double since: 0  // news after this event is new (the mark, as it was when the card was opened)
    property double sinceAt: 0
    property var now: Date.now()
    readonly property var glyph: Ui.workGlyph(card)
    readonly property var fresh: card.news.filter(n => n.id > since)
    readonly property var news: fresh.length ? fresh.slice(0, 10) : card.news.slice(0, 5)
    readonly property bool narrow: width < 760
    readonly property var stateLook: ({ needs: { text: qsTr("Needs you"), icon: "circle-alert", tint: Ui.bad }, ready: { text: qsTr("Ready to merge"), icon: "git-merge", tint: Ui.ok },
                                        working: { text: qsTr("Working"), icon: "", tint: Ui.accent } })[card.group] || null
    signal back()
    signal closed()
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
        font.capitalization: Font.AllUppercase; font.letterSpacing: 0.6
        elide: Text.ElideRight
    }
    component Box: Rectangle {
        default property alias rows: boxCol.data
        Layout.fillWidth: true
        implicitHeight: boxCol.implicitHeight + 8
        radius: Math.max(Ui.smallRadius, 4)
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
        property string tip: ""
        property bool clickable: false
        signal tapped()
        width: parent ? parent.width : 0
        height: 32
        radius: Ui.smallRadius
        color: clickable && lnHover.hovered ? Ui.selection : "transparent"
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 8; anchors.rightMargin: 8
            spacing: 9
            Icon { name: ln.icon; size: 14; color: Ui.ink(ln.tint) }
            Text { id: lnText; Layout.fillWidth: true; textFormat: Text.PlainText; text: ln.text; color: Ui.text; font.pixelSize: Ui.fontSmall + 1; elide: Text.ElideRight }
            Text { textFormat: Text.PlainText; text: ln.end; color: Ui.muted; font.pixelSize: Ui.fontSmall }
        }
        KeyPress { id: lnKey; enabled: ln.clickable; onPressed: ln.tapped() }
        HoverHandler { id: lnHover; cursorShape: ln.clickable ? Qt.PointingHandCursor : Qt.ArrowCursor }
        TapHandler { enabled: ln.clickable; gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: ln.tapped() }
        Tip.shown: (lnHover.hovered || lnKey.activeFocus && Ui.showsFocus) && (tip !== "" || lnText.truncated)
        Tip.text: tip || text
        Accessible.role: clickable ? Accessible.Button : Accessible.StaticText
        Accessible.name: text + (end ? ", " + end : "")
        Accessible.onPressAction: if (clickable) tapped()
    }

    RowLayout {
        id: head
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        anchors.leftMargin: 10; anchors.rightMargin: 10
        height: 60
        spacing: 9
        IconButton { objectName: "workBack"; icon: "arrow-left"; tip: qsTr("Back to the list"); onClicked: wd.back() }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            RowLayout {
                spacing: 8
                Text {
                    objectName: "workDetailTitle"
                    Layout.fillWidth: true
                    Layout.maximumWidth: Math.ceil(implicitWidth)
                    textFormat: Text.PlainText
                    text: wd.card.title
                    color: Ui.strong; font.pixelSize: Ui.fontBody + 1; font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                Chip { visible: !!wd.stateLook; text: wd.stateLook ? wd.stateLook.text : ""; icon: wd.stateLook ? wd.stateLook.icon : ""; tint: wd.stateLook ? wd.stateLook.tint : Ui.muted; ink: Ui.ink(tint); filled: true }
                Item { Layout.fillWidth: true }
            }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: [(backend.models, backend.modelLabel(wd.card.model_id || "")), wd.card.started ? qsTr("started %1").arg(Ui.moment(wd.card.started, wd.now)) : "",
                       wd.card.steps ? qsTr("%1 of %2 steps").arg(wd.card.steps.done).arg(wd.card.steps.total) : ""].filter(x => x).join(" · ")
                color: Ui.muted; font.pixelSize: Ui.fontSmall
                elide: Text.ElideRight
            }
        }
        PrimaryButton { objectName: "workOpenChat"; Layout.preferredHeight: 30; quiet: true; icon: "message-square"; text: qsTr("Open chat"); onClicked: wd.openChat() }
        CloseButton { objectName: "workDetailClose"; onClicked: wd.closed() }
    }
    Rectangle { id: rule; anchors.left: parent.left; anchors.right: parent.right; anchors.top: head.bottom; height: 1; color: Ui.line }

    Flickable {
        id: flick
        objectName: "workDetailScroll"
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: rule.bottom; anchors.bottom: parent.bottom
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: width
        contentHeight: body.implicitHeight + 40
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded; width: 6 }
        GridLayout {
            id: body
            x: 20; y: 20
            width: flick.width - 40
            columns: wd.narrow ? 1 : 2
            columnSpacing: 28; rowSpacing: 22
            ColumnLayout {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                Layout.preferredWidth: 3
                spacing: 22
                Repeater {
                    model: KeyedModel { key: "id"; rows: wd.card.asks }
                    delegate: Rectangle {
                        id: askBox
                        objectName: "workDetailAsk"
                        required property var modelData
                        readonly property bool question: modelData.kind === "question"
                        Layout.fillWidth: true
                        implicitHeight: (question ? askCard : other).implicitHeight + 28
                        radius: Math.max(Ui.smallRadius, 6)
                        color: Ui.surface
                        border.color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.55)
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
                            Icon { name: "shield-check"; size: 15; color: Ui.ink(Ui.warn) }
                            Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: Ui.inboxTitle(askBox.modelData); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold; wrapMode: Text.Wrap }
                            PrimaryButton { Layout.preferredHeight: 30; text: qsTr("Review"); onClicked: wd.openInboxAt(askBox.modelData.id) }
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
                ColumnLayout {
                    visible: !!wd.card.report || (wd.card.error || "") !== "" || Ui.workLine(wd.card) !== ""
                    Layout.fillWidth: true
                    spacing: 8
                    Label { text: wd.card.report ? (wd.card.group === "working" || wd.card.group === "needs" ? qsTr("Result so far") : qsTr("Result")) : wd.card.group === "working" ? qsTr("Now") : qsTr("Result") }
                    Text {
                        visible: (wd.card.error || "") !== ""
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: wd.card.error || ""
                        color: Ui.ink(Ui.bad); font.pixelSize: Ui.fontBody
                        wrapMode: Text.Wrap
                    }
                    Text {
                        visible: !wd.card.report && text !== "" && text !== wd.card.error
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: Ui.workLine(wd.card)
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
                        color: moreHover.hovered ? Ui.strong : Ui.link; font.pixelSize: Ui.fontSmall + 1
                        KeyPress { inset: false; onPressed: wd.openChat() }
                        HoverHandler { id: moreHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: wd.openChat() }
                    }
                }
            }
            ColumnLayout {
                visible: wd.card.proof.length + wd.card.pulls.length + wd.card.artifacts.length + wd.card.checked_by.length > 0
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                Layout.preferredWidth: 2
                spacing: 22
                ColumnLayout {
                    visible: wd.card.proof.length > 0
                    Layout.fillWidth: true
                    spacing: 8
                    Label { text: wd.card.proof_total > wd.card.proof.length ? qsTr("Proof · the latest %1 of %2").arg(wd.card.proof.length).arg(wd.card.proof_total) : qsTr("Proof") }
                    Flow { // the newest large, the others under it
                        id: proof
                        Layout.fillWidth: true
                        spacing: 8
                        Repeater {
                            model: wd.card.proof
                            delegate: WorkPic {
                                required property var modelData
                                required property int index
                                media: modelData
                                width: index === 0 ? proof.width : Math.floor((proof.width - 16) / 3)
                                height: Math.round(width * 0.6)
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
                            radius: Math.max(Ui.smallRadius, 4)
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
                                Icon { name: prBox.look.icon; size: 15; color: Ui.ink(prBox.look.tint) }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 3
                                    Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: prBox.modelData.title || qsTr("Untitled request"); color: Ui.strong; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.Medium; elide: Text.ElideRight }
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 5
                                        Text { Layout.fillWidth: true; Layout.maximumWidth: Math.ceil(implicitWidth); textFormat: Text.PlainText; text: prBox.modelData.repo + " #" + prBox.modelData.number; color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono; elide: Text.ElideRight }
                                        Icon { visible: !!prBox.glyph; name: prBox.glyph ? prBox.glyph.icon : ""; size: 12; color: prBox.glyph ? Ui.ink(prBox.glyph.tint) : Ui.muted }
                                        Text { visible: !!prBox.glyph; textFormat: Text.PlainText; text: prBox.glyph ? prBox.glyph.word : ""; color: prBox.glyph ? Ui.ink(prBox.glyph.tint) : Ui.muted; font.pixelSize: Ui.fontSmall }
                                        Item { Layout.fillWidth: true }
                                    }
                                }
                                Tag { visible: !prBox.modelData.ready; text: prBox.look.text; tone: prBox.modelData.state === "open" ? Ui.muted : prBox.look.tint }
                                PrimaryButton { objectName: "workDetailReview"; visible: prBox.modelData.ready === true; Layout.preferredHeight: 28; text: qsTr("Review and merge"); quiet: true; onClicked: wd.openPull(prBox.modelData) }
                            }
                        }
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
                                icon: Ui.artifactIcon(modelData.kind); tint: Ui.accent
                                text: modelData.title
                                end: ((modelData.version || 1) > 1 ? qsTr("v%1 · ").arg(modelData.version) : "") + schedule.ago(modelData.updated || 0, wd.now)
                                clickable: true
                                onTapped: backend.openArtifact(modelData.id, 0, false, true)
                            }
                        }
                    }
                }
                ColumnLayout {
                    visible: wd.card.checked_by.length > 0
                    Layout.fillWidth: true
                    spacing: 8
                    Label { text: qsTr("Checked by") }
                    Box {
                        Repeater {
                            model: wd.card.checked_by
                            delegate: Line {
                                required property var modelData
                                readonly property var look: Ui.workStageLook(modelData.state)
                                objectName: "workCheck"
                                icon: look.icon; tint: look.tint
                                text: Ui.stageName(modelData.stage) || modelData.stage
                                end: Ui.workStage(modelData.state)
                                tip: modelData.detail || ""
                                clickable: (modelData.thread_id || "") !== ""
                                onTapped: backend.selectThread(modelData.thread_id)
                            }
                        }
                    }
                }
            }
        }
    }
}
