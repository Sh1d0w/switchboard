import QtQuick
import Switchboard
import QtQuick.Controls
import QtQuick.Layouts

// One piece of work in full: what came of it, its question, its requests and who checked it, its
// proof, then the agent's report and artifacts beside what is new since the user last looked.
Item {
    id: wd
    objectName: "workDetail"
    required property var card
    property bool alone: false // (in the list's place: a way back to it)
    property string backTip: qsTr("Back to the list")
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
    onCardIdChanged: { flick.contentY = 0; picked = "" }
    readonly property bool slim: width < 664 // one column, and the title under the buttons
    readonly property string who: {
        const r = card.kind === "coordinator" ? qsTr("coordinator") : Ui.roleName(card.role) || qsTr("agent")
        return r.charAt(0).toUpperCase() + r.slice(1)
    }
    // ---- the proof shown large: the one picked, else the newest
    property string picked: ""
    readonly property int proofAt: Math.max(0, card.proof.findIndex(p => p.sha === picked))
    readonly property var proofNow: card.proof[proofAt] || ({})
    function proofSize(m) {
        return m.w > 0 && m.h > 0 ? "%1 × %2".arg(m.w).arg(m.h) : Ui.isVideo(m.mime || "") ? qsTr("Video") : Ui.isImage(m.mime || "") ? qsTr("Picture") : qsTr("Document")
    }
    // a request's checks, or what else stands in its way
    function pullStand(pr) {
        return pr.conflict ? qsTr("Conflicts") : pr.changes_requested ? qsTr("Changes requested")
             : ({ passing: qsTr("Checks passing"), failing: qsTr("Checks failing"), pending: qsTr("Checks running") })[pr.checks] || ""
    }
    signal back()
    signal openChat()
    signal openPull(var pr)
    signal openArtifact(string id)
    signal openMedia(int index)
    signal openInboxAt(string id)
    signal linkActivated(string link)

    component Words: Text { textFormat: Text.PlainText; color: Ui.muted; font.pixelSize: Ui.fontSmall }
    component Heading: RowLayout {
        id: hd
        property alias text: hdText.text
        property alias size: hdText.font.pixelSize
        property int count: 0
        property string note: ""
        Layout.fillWidth: true
        spacing: 9
        Text { id: hdText; textFormat: Text.PlainText; color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold }
        Words { visible: hd.count > 0; text: hd.count; font.pixelSize: Ui.fontBody; font.weight: Font.Medium }
        Words { Layout.fillWidth: true; text: hd.note; horizontalAlignment: Text.AlignRight; elide: Text.ElideRight }
    }
    component Fact: Row {
        id: fact
        property alias icon: factIcon.name
        property alias text: factText.text
        visible: text !== ""
        spacing: 6
        Icon { id: factIcon; anchors.verticalCenter: parent.verticalCenter; size: 14; color: Ui.muted }
        Words { id: factText; width: Math.min(implicitWidth, fact.parent.width - 20); elide: Text.ElideRight }
    }
    component Title: Text {
        textFormat: Text.PlainText
        text: wd.card.title
        color: Ui.strong; font.pixelSize: Ui.fontHead; font.weight: Font.DemiBold
        wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
    }

    ColumnLayout { // (it stays while the rest scrolls)
        id: head
        x: body.edge; y: 16
        width: body.width
        spacing: 10
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            IconButton { objectName: "workBack"; Layout.leftMargin: -8; Layout.alignment: Qt.AlignTop; Layout.topMargin: 2; visible: wd.alone; icon: "arrow-left"; tip: wd.backTip; onClicked: wd.back() }
            Title {
                objectName: wd.slim ? "" : "workDetailTitle"
                visible: !wd.slim
                Layout.fillWidth: true
                Layout.maximumWidth: Math.ceil(implicitWidth)
            }
            Chip {
                objectName: "workDetailState"
                visible: !!wd.stateLook
                Layout.leftMargin: wd.slim ? 0 : 4
                Layout.alignment: wd.slim ? Qt.AlignVCenter : Qt.AlignTop
                Layout.topMargin: wd.slim ? 0 : 6
                text: wd.stateLook ? wd.stateLook.text : ""; icon: wd.stateLook ? wd.stateLook.icon : ""
                tint: wd.stateLook ? wd.stateLook.tint : Ui.muted; ink: tint; filled: true
            }
            Item { Layout.fillWidth: true; Layout.preferredWidth: 0 }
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
        Title { objectName: wd.slim ? "workDetailTitle" : ""; visible: wd.slim; Layout.fillWidth: true }
    }
    Flickable {
        id: flick
        objectName: "workDetailScroll"
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: head.bottom; anchors.topMargin: 8; anchors.bottom: parent.bottom
        enabled: !menu.menuOpen // (a tap in the menu would also reach what is under it)
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: width
        contentHeight: body.implicitHeight + 28
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded; width: 6 }
        readonly property Item focused: wd.visible ? Window.activeFocusItem : null
        property Item lastFocused: null // (a click, or the focus back from a dialog or another window, scrolls nothing)
        onFocusedChanged: {
            if (Ui.focusAway(flick, focused)) return
            if (Ui.keyFocus && focused !== lastFocused && Ui.within(body, focused)) Qt.callLater(bringIn)
            lastFocused = focused
        }
        function bringIn() { if (focused && Ui.within(body, focused)) Ui.bringIn(flick, focused) }
        ColumnLayout {
            id: body
            readonly property int edge: wd.slim ? 20 : 32
            x: edge
            width: Math.min(880, flick.width - 2 * edge)
            spacing: 24
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 12
                Text {
                    objectName: "workDetailOutcome"
                    visible: text !== "" && wd.card.outcome !== wd.card.error
                    Layout.fillWidth: true
                    textFormat: Text.PlainText // (agent-written)
                    text: (backend.models, backend.providers, backend.withModelNames(wd.card.outcome))
                    color: Ui.text; font.pixelSize: Ui.fontLarge
                    wrapMode: Text.Wrap
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: wd.slim ? 12 : 18
                    Fact { objectName: "workDetailWho"; icon: "bot"; text: [wd.who, (backend.models, backend.providers, backend.modelFriendly(wd.card.model_id || ""))].filter(x => x).join(" · ") }
                    Fact { icon: "clock"; text: wd.card.started ? qsTr("Started %1").arg(Ui.moment(wd.card.started, wd.now)) : "" }
                    Fact { icon: "list-checks"; text: wd.card.steps ? qsTr("%1 of %2 steps").arg(wd.card.steps.done).arg(wd.card.steps.total) : "" }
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
            ColumnLayout { // ---- its requests, and who checked the work
                id: review
                objectName: "workReview"
                readonly property bool pulls: wd.card.pulls.length > 0
                readonly property bool checks: wd.card.checked_by.length > 0
                visible: pulls || checks
                Layout.fillWidth: true
                spacing: 10
                Heading { text: !review.pulls ? qsTr("Agent checks") : wd.card.pulls.length === 1 ? qsTr("Pull request") : qsTr("Pull requests"); count: wd.card.pulls.length > 1 ? wd.card.pulls.length : 0 }
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: bundle.implicitHeight + 2
                    radius: Ui.cardCorner
                    color: Ui.surface
                    border.color: Ui.line
                    Column {
                        id: bundle
                        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 1
                        Repeater {
                            model: wd.card.pulls
                            delegate: Rectangle {
                                id: prBox
                                objectName: "workDetailPull"
                                required property var modelData
                                required property int index
                                readonly property var look: Ui.prLook(modelData.state, modelData.draft)
                                readonly property var glyph: modelData.state === "open" ? Ui.prGlyph(modelData) : null
                                width: bundle.width
                                implicitHeight: prCol.implicitHeight + 24
                                topLeftRadius: index === 0 ? Ui.cardCorner - 1 : 0; topRightRadius: topLeftRadius
                                bottomLeftRadius: index === wd.card.pulls.length - 1 && !review.checks ? Ui.cardCorner - 1 : 0; bottomRightRadius: bottomLeftRadius
                                color: prHover.hovered ? Ui.selection : "transparent"
                                Rectangle { visible: prBox.index > 0; width: parent.width; height: 1; color: Ui.line }
                                KeyPress { corner: Ui.cardCorner; onPressed: wd.openPull(prBox.modelData) }
                                HoverHandler { id: prHover; cursorShape: Qt.PointingHandCursor }
                                TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: wd.openPull(prBox.modelData) }
                                Accessible.role: Accessible.Button
                                Accessible.name: prBox.modelData.title + ", " + prBox.modelData.repo + " #" + prBox.modelData.number
                                Accessible.onPressAction: wd.openPull(prBox.modelData)
                                RowLayout {
                                    id: prCol
                                    anchors.left: parent.left; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                    anchors.leftMargin: 14; anchors.rightMargin: 14
                                    spacing: 12
                                    Icon { name: prBox.look.icon; size: 17; color: prBox.look.tint }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        Text { Layout.fillWidth: true; textFormat: Text.PlainText; text: prBox.modelData.title || qsTr("Untitled request"); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold; elide: Text.ElideRight }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 6
                                            Words { Layout.fillWidth: true; Layout.maximumWidth: Math.ceil(implicitWidth); text: prBox.modelData.repo + " #" + prBox.modelData.number; font.family: Ui.mono; elide: Text.ElideRight }
                                            Icon { visible: !!prBox.glyph; Layout.leftMargin: 6; name: prBox.glyph ? prBox.glyph.icon : ""; size: 12; color: prBox.glyph ? prBox.glyph.tint : Ui.muted }
                                            Words { objectName: "workPullChecks"; visible: !!prBox.glyph; text: prBox.glyph ? wd.pullStand(prBox.modelData) : ""; color: prBox.glyph ? prBox.glyph.tint : Ui.muted }
                                            Item { Layout.fillWidth: true }
                                        }
                                    }
                                    Tag { visible: !prBox.modelData.ready; text: prBox.look.text; tone: prBox.modelData.state === "open" ? Ui.muted : prBox.look.tint }
                                    PrimaryButton { objectName: "workDetailReview"; visible: prBox.modelData.ready === true; Layout.preferredHeight: 32; text: body.width < 480 ? qsTr("Review") : qsTr("Review and merge"); Accessible.name: qsTr("Review and merge"); onClicked: wd.openPull(prBox.modelData) }
                                }
                            }
                        }
                        Rectangle {
                            visible: review.checks
                            width: bundle.width
                            implicitHeight: checkFlow.implicitHeight + 16
                            color: Ui.bg
                            topLeftRadius: review.pulls ? 0 : Ui.cardCorner - 1; topRightRadius: topLeftRadius
                            bottomLeftRadius: Ui.cardCorner - 1; bottomRightRadius: bottomLeftRadius
                            Rectangle { visible: review.pulls; width: parent.width; height: 1; color: Ui.line }
                            Flow {
                                id: checkFlow
                                anchors.left: parent.left; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                anchors.leftMargin: 14; anchors.rightMargin: 14
                                spacing: wd.slim ? 12 : 22
                                Words { visible: review.pulls; height: 24; verticalAlignment: Text.AlignVCenter; text: qsTr("Agent checks"); font.weight: Font.Medium }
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
                                            spacing: 6
                                            Icon {
                                                objectName: "workCheckIcon"
                                                anchors.verticalCenter: parent.verticalCenter
                                                name: chk.look.icon; size: 15; color: chk.look.tint
                                                RotationAnimation on rotation { running: chk.modelData.state === "running" && chk.visible; from: 0; to: 360; duration: 1100; loops: Animation.Infinite }
                                                SlowFade on opacity { running: chk.modelData.state === "waiting" && chk.visible }
                                            }
                                            Words {
                                                anchors.verticalCenter: parent.verticalCenter
                                                text: (Ui.stageName(chk.modelData.stage) || chk.modelData.stage) + " " + Ui.workStage(chk.modelData.state)
                                                color: chkHover.hovered && chk.clickable ? Ui.strong : Ui.text
                                            }
                                            Icon { visible: chk.clickable; anchors.verticalCenter: parent.verticalCenter; name: "chevron-right"; size: 13; color: Ui.muted }
                                        }
                                        KeyPress { id: chkKey; inset: false; enabled: chk.clickable; onPressed: backend.selectThread(chk.modelData.thread_id) }
                                        HoverHandler { id: chkHover; cursorShape: chk.clickable ? Qt.PointingHandCursor : Qt.ArrowCursor }
                                        TapHandler { enabled: chk.clickable; onTapped: backend.selectThread(chk.modelData.thread_id) }
                                        Tip.shown: (chkHover.hovered || chkKey.activeFocus && Ui.showsFocus) && !!modelData.detail
                                        Tip.text: (backend.models, backend.providers, backend.withModelNames(modelData.detail || ""))
                                    }
                                }
                            }
                        }
                    }
                }
            }
            ColumnLayout { // ---- its proof: one large and whole, the others to pick from
                id: proof
                objectName: "workProof"
                readonly property int count: wd.card.proof.length
                readonly property bool beside: !wd.slim && count > 1 && count < 4
                visible: count > 0
                Layout.fillWidth: true
                spacing: 10
                Heading { text: qsTr("Proof"); count: proof.count > 1 ? proof.count : 0; note: wd.card.proof_total > proof.count ? qsTr("The latest %1 of %2").arg(proof.count).arg(wd.card.proof_total) : "" }
                GridLayout {
                    Layout.fillWidth: true
                    columns: proof.beside ? 2 : 1
                    columnSpacing: 14; rowSpacing: 10
                    WorkPic {
                        id: large
                        readonly property real wide: body.width - (proof.beside ? 264 : 0)
                        Layout.fillWidth: true
                        Layout.preferredHeight: Math.round(Math.min(380, wide / (wd.slim ? 1.6 : 2.06))) // (a wide window's screenshot fills it)
                        Layout.alignment: Qt.AlignTop
                        media: wd.proofNow
                        radius: Ui.rowCorner
                        onTapped: wd.openMedia(wd.proofAt)
                        Rectangle {
                            visible: large.drawn
                            anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 10
                            width: 30; height: 30; radius: width / 2
                            color: Qt.rgba(0, 0, 0, 0.55)
                            Icon { anchors.centerIn: parent; name: "maximize-2"; size: 14; color: "white" }
                        }
                    }
                    Words { objectName: "workProofName"; visible: proof.count === 1; Layout.fillWidth: true; text: (wd.proofNow.caption || wd.proofNow.name || "") + " · " + wd.proofSize(wd.proofNow); elide: Text.ElideRight }
                    GridLayout {
                        visible: proof.count > 1
                        Layout.preferredWidth: proof.beside ? 250 : body.width
                        Layout.fillWidth: !proof.beside
                        Layout.alignment: Qt.AlignTop
                        columns: proof.beside ? 1 : wd.slim ? 2 : 3
                        columnSpacing: 10; rowSpacing: 6
                        uniformCellWidths: true
                        Repeater {
                            model: KeyedModel { key: "sha"; rows: wd.card.proof }
                            delegate: Rectangle {
                                id: choice
                                objectName: "workProofChoice"
                                required property var modelData
                                required property int index
                                readonly property bool shown: index === wd.proofAt
                                Layout.fillWidth: true
                                implicitHeight: 66
                                radius: Ui.rowCorner
                                color: shown || choiceHover.hovered ? Ui.selection : "transparent"
                                border.width: shown ? 2 : 0
                                border.color: Ui.accent
                                RowLayout {
                                    anchors.fill: parent
                                    anchors.margins: 8
                                    spacing: 12
                                    WorkPic { Layout.preferredWidth: wd.slim ? 63 : 80; Layout.preferredHeight: wd.slim ? 40 : 50; interactive: false; media: choice.modelData }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2
                                        Text { id: choiceName; Layout.fillWidth: true; textFormat: Text.PlainText; text: choice.modelData.caption || choice.modelData.name || ""; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.Medium; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight }
                                        Words { Layout.fillWidth: true; text: wd.proofSize(choice.modelData); elide: Text.ElideRight }
                                    }
                                }
                                KeyPress { id: choiceKey; onPressed: wd.picked = choice.modelData.sha }
                                HoverHandler { id: choiceHover; cursorShape: Qt.PointingHandCursor }
                                TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: wd.picked = choice.modelData.sha }
                                Tip.shown: (choiceHover.hovered || choiceKey.activeFocus && Ui.showsFocus) && choiceName.truncated
                                Tip.text: choiceName.text
                                Accessible.role: Accessible.Button
                                Accessible.name: choiceName.text + (shown ? ", " + qsTr("shown") : "")
                                Accessible.onPressAction: wd.picked = choice.modelData.sha
                            }
                        }
                    }
                }
            }
            Rectangle { visible: details.visible; Layout.fillWidth: true; Layout.bottomMargin: -4; implicitHeight: 1; color: Ui.line }
            GridLayout { // ---- what the agent says, beside what happened
                id: details
                readonly property bool says: !!wd.card.report || (wd.card.error || "") !== "" || wd.step !== ""
                readonly property bool story: says || wd.card.artifacts.length > 0
                readonly property bool both: story && wd.news.length > 0
                readonly property bool pair: both && !wd.slim
                visible: story || wd.news.length > 0
                Layout.fillWidth: true
                columns: pair ? 2 : 1
                columnSpacing: 26; rowSpacing: 18
                ColumnLayout {
                    visible: details.story
                    Layout.fillWidth: true
                    Layout.preferredWidth: details.pair ? (body.width - 26) * 0.56 : body.width
                    Layout.alignment: Qt.AlignTop
                    spacing: 18
                    ColumnLayout {
                        objectName: "workSays"
                        visible: details.says
                        Layout.fillWidth: true
                        spacing: 10
                        Heading { text: !wd.card.report && wd.card.group === "working" ? qsTr("Now") : wd.card.group === "working" || wd.card.group === "needs" ? qsTr("Result so far") : qsTr("What changed") }
                        Text {
                            objectName: "workDetailError"
                            visible: text !== ""
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: (backend.models, backend.providers, backend.withModelNames(wd.card.error || ""))
                            color: Ui.bad; font.pixelSize: Ui.fontBody
                            wrapMode: Text.Wrap
                        }
                        Text {
                            visible: !wd.card.report && text !== ""
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: (backend.models, backend.providers, backend.withModelNames(wd.step))
                            color: Ui.text; font.pixelSize: Ui.fontBody
                            wrapMode: Text.Wrap
                        }
                        MarkdownText {
                            objectName: "workReport"
                            visible: !!wd.card.report
                            Layout.fillWidth: true
                            md: wd.card.report || ""
                            onLinkActivated: (link) => wd.linkActivated(link)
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
                        Heading { size: Ui.fontBody; text: wd.card.artifacts.length === 1 ? qsTr("Artifact") : qsTr("Artifacts"); count: wd.card.artifacts.length > 1 ? wd.card.artifacts.length : 0 }
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: files.implicitHeight + 8
                            radius: Ui.rowCorner
                            color: Ui.surface
                            border.color: Ui.line
                            Column {
                                id: files
                                anchors.left: parent.left; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; anchors.leftMargin: 4; anchors.rightMargin: 4
                                Repeater {
                                    model: wd.card.artifacts
                                    delegate: Rectangle {
                                        id: file
                                        objectName: "workDetailArtifact"
                                        required property var modelData
                                        readonly property string stand: ((modelData.version || 1) > 1 ? qsTr("v%1 · ").arg(modelData.version) : "") + schedule.ago(modelData.updated || 0, wd.now)
                                        width: files.width
                                        implicitHeight: 48
                                        radius: Ui.thumbCorner
                                        color: fileHover.hovered ? Ui.selection : "transparent"
                                        RowLayout {
                                            anchors.fill: parent
                                            anchors.leftMargin: 8; anchors.rightMargin: 8
                                            spacing: 10
                                            Icon { name: Ui.artifactIcon(file.modelData.kind); size: 16; color: Ui.accentInk }
                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 2
                                                Text { id: fileName; Layout.fillWidth: true; textFormat: Text.PlainText; text: file.modelData.title; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.Medium; elide: Text.ElideRight }
                                                Words { Layout.fillWidth: true; text: file.stand; elide: Text.ElideRight }
                                            }
                                            Icon { name: "chevron-right"; size: 14; color: Ui.muted }
                                        }
                                        KeyPress { id: fileKey; onPressed: wd.openArtifact(file.modelData.id) }
                                        HoverHandler { id: fileHover; cursorShape: Qt.PointingHandCursor }
                                        TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: wd.openArtifact(file.modelData.id) }
                                        Tip.shown: (fileHover.hovered || fileKey.activeFocus && Ui.showsFocus) && fileName.truncated
                                        Tip.text: fileName.text
                                        Accessible.role: Accessible.Button
                                        Accessible.name: file.modelData.title + ", " + file.stand
                                        Accessible.onPressAction: wd.openArtifact(file.modelData.id)
                                    }
                                }
                            }
                        }
                    }
                }
                Item {
                    objectName: "workActivity"
                    visible: wd.news.length > 0
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredWidth: details.pair ? (body.width - 26) * 0.44 : body.width
                    implicitHeight: activity.y + activity.implicitHeight
                    Rectangle { visible: details.both; width: details.pair ? 1 : parent.width; height: details.pair ? parent.height : 1; color: Ui.line }
                    ColumnLayout {
                        id: activity
                        x: details.pair ? 22 : 0
                        y: details.both && !details.pair ? 18 : 0
                        width: parent.width - x
                        spacing: 0
                        Heading {
                            Layout.bottomMargin: 4
                            objectName: "workNewsTitle"
                            text: qsTr("Activity")
                            note: !wd.fresh.length ? qsTr("Latest") : wd.sinceAt > 0 ? qsTr("New since %1").arg(Ui.moment(wd.sinceAt, wd.now)) : qsTr("New")
                        }
                        Repeater {
                            model: wd.news
                            delegate: Item {
                                id: log
                                objectName: "workNews"
                                required property var modelData
                                required property int index
                                readonly property var look: Ui.workNewsLook(modelData)
                                readonly property string ago: schedule.ago(modelData.ts, wd.now)
                                Layout.fillWidth: true
                                implicitHeight: Math.max(wd.slim ? 34 : 40, logText.implicitHeight + 16)
                                Rectangle { visible: log.index > 0; x: 7; width: 1; height: parent.height / 2 - 11; color: Ui.line }
                                Rectangle { visible: log.index < wd.news.length - 1; x: 7; width: 1; y: parent.height / 2 + 11; height: parent.height / 2 - 11; color: Ui.line }
                                RowLayout {
                                    anchors.fill: parent
                                    spacing: 10
                                    Icon { name: log.look.icon; size: 15; color: log.look.tint }
                                    Text {
                                        id: logText
                                        Layout.fillWidth: true
                                        textFormat: Text.PlainText
                                        text: (backend.models, backend.providers, backend.withModelNames(log.modelData.text))
                                        color: Ui.text; font.pixelSize: Ui.fontBody
                                        wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight
                                    }
                                    Words { text: log.ago }
                                }
                                HoverHandler { id: logHover }
                                Tip.shown: logHover.hovered && logText.truncated
                                Tip.text: logText.text
                                Accessible.role: Accessible.StaticText
                                Accessible.name: logText.text + ", " + log.ago
                            }
                        }
                    }
                }
            }
        }
    }
}
