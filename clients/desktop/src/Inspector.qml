import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The panel beside the chat: the open chat's changes and pull requests, the project's
// artifacts (one opens in the large view), its memory and skills. Its tabs are the chat
// dock's pills (ChatDock.qml), in the same order and with the same icons.
Rectangle {
    id: ins
    property string tab: "changes" // changes | pulls | artifacts | memory | skills
    // The coordinator (lean) changes no code: no Changes tab. The tab asked for stays as it
    // is (a chat switch never writes it), so an agent's chat shows Changes again; what shows
    // is shownTab, the first tab when the one asked for isn't there.
    property bool lean: false
    readonly property var tabs: lean ? ["pulls", "artifacts", "memory", "skills"] : ["changes", "pulls", "artifacts", "memory", "skills"]
    readonly property string shownTab: tabs.indexOf(tab) >= 0 ? tab : tabs[0]
    // open requests in the open chat's tree (as the dock's pill and the tab's "This chat")
    readonly property int chatOpenPulls: (backend.threads, backend.pulls.filter(pr => pr.state === "open" && backend.threadId !== ""
                                                                                   && backend.isUnder(pr.thread_id, backend.threadId)).length)
    signal close()
    signal useSkill(string name) // from the Skills tab: "/name " into the composer
    signal browseArtifacts() // the project's Artifacts browser (search, delete)
    signal openMemory(string path) // a memory file, large over the window (MemoryViewer)
    signal newMemoryNote()         // a new memory note, written there
    property bool changesExpanded: false // (the Changes tab's large view shows: this one waits)
    signal expandChanges()
    readonly property alias changes: changesView
    // its edge toward the chat drags to resize it; a double click gives back the default
    signal resizeTo(real w)
    signal resizeDone()
    signal resetWidth()
    readonly property alias resizing: grip.pressed
    color: Ui.sidebar
    clip: true

    // the tabs: the dock's order and icons (the icons go when the panel is too narrow for them)
    readonly property var allTabs: [
        { key: "changes", label: qsTr("Changes"), icon: "git-compare", keys: "Ctrl+Shift+D" },
        { key: "pulls", label: qsTr("Pull requests"), icon: "git-pull-request", keys: qsTr("Pull requests (Ctrl+Shift+P)") },
        { key: "artifacts", label: qsTr("Artifacts"), icon: "layers", keys: "Ctrl+Shift+A" },
        { key: "memory", label: qsTr("Memory"), icon: "book-open", keys: "Ctrl+Shift+M" },
        { key: "skills", label: qsTr("Skills"), icon: "wand-sparkles", keys: "Ctrl+Shift+K" }
    ]
    readonly property var shownTabs: allTabs.filter(t => tabs.indexOf(t.key) >= 0)
    // The tabs' form: the first that fits the panel's width (measured, so translations fit too):
    // 0 icons, roomy · 1 icons, tighter · 2 icons, "PRs" · 3 no icons (narrower than 500: "PRs")
    function tabText(t, form) {
        return (t.key === "pulls" && (form === 2 || (form === 3 && width < 500)) ? qsTr("PRs") : t.label)
             + (t.key === "artifacts" && backend.artifacts.length ? "  " + backend.artifacts.length
              : t.key === "pulls" && chatOpenPulls ? "  " + chatOpenPulls : "")
    }
    FontMetrics { id: tabFont; font.pixelSize: Ui.fontSmall + 1 }
    FontMetrics { id: tabFontOn; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.DemiBold }
    function tabPadOf(form) { return form === 0 || (form === 3 && width >= 440) ? 24 : 16 }
    function tabsWidth(form) {
        let w = 10 + 8 + 28 + 2 * shownTabs.length // (margins, the close button, the gaps)
        for (const t of shownTabs)
            w += Math.ceil((t.key === shownTab ? tabFontOn : tabFont).advanceWidth(tabText(t, form))) + tabPadOf(form) + (form < 3 ? 20 : 0)
        return w
    }
    readonly property int tabForm: tabsWidth(0) <= width ? 0 : tabsWidth(1) <= width ? 1 : tabsWidth(2) <= width ? 2 : 3
    readonly property bool tabIcons: tabForm < 3
    readonly property int tabPad: tabPadOf(tabForm)

    Rectangle {
        width: grip.pressed || grip.containsMouse ? 2 : 1
        height: parent.height
        color: grip.pressed || grip.containsMouse ? Ui.accent : Ui.line
        Behavior on color { ColorAnimation { duration: Ui.fast } }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 1
        spacing: 0

        Rectangle { // tabs
            Layout.fillWidth: true
            implicitHeight: 52
            color: "transparent"
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 8
                spacing: 2
                Repeater {
                    model: ins.shownTabs
                    Rectangle {
                        required property var modelData
                        objectName: "inspectorTab"
                        readonly property bool on: ins.shownTab === modelData.key
                        implicitWidth: trow.implicitWidth + ins.tabPad
                        implicitHeight: 30
                        radius: Math.max(Ui.smallRadius, 6)
                        color: on ? Ui.selection : th.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
                        Behavior on color { ColorAnimation { duration: Ui.fast } }
                        Row {
                            id: trow
                            anchors.centerIn: parent
                            spacing: 6
                            Icon {
                                visible: ins.tabIcons
                                anchors.verticalCenter: parent.verticalCenter
                                name: modelData.icon
                                size: 14
                                color: tl.color
                            }
                            Text {
                                textFormat: Text.PlainText
                                id: tl
                                anchors.verticalCenter: parent.verticalCenter
                                text: ins.tabText(modelData, ins.tabForm)
                                color: on ? Ui.strong : Ui.muted
                                font.pixelSize: Ui.fontSmall + 1
                                font.weight: on ? Font.DemiBold : Font.Normal
                            }
                        }
                        HoverHandler { id: th; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: ins.tab = modelData.key }
                        ToolTip.visible: th.hovered
                        ToolTip.text: modelData.keys
                        ToolTip.delay: 600
                    }
                }
                Item { Layout.fillWidth: true }
                IconButton { icon: "x"; tip: qsTr("Close panel (Ctrl+B)"); onClicked: ins.close() }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Ui.line }
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            // (by the children's order: the Changes view stays for every chat, the large view's
            //  source, though the coordinator has no tab for it)
            currentIndex: ["changes", "artifacts", "memory", "skills", "pulls"].indexOf(ins.shownTab)
            ChangesView {
                id: changesView
                objectName: "changesView"
                visible: ins.visible && ins.shownTab === "changes" && !ins.changesExpanded
                suspended: ins.changesExpanded
                onExpandRequested: ins.expandChanges()
            }
            Item {
                // the project's artifacts, newest first; one opens in the large view
                ListView {
                    id: arts
                    anchors.fill: parent
                    clip: true
                    topMargin: 6
                    model: backend.artifacts.slice().sort((a, b) => (b.updated || 0) - (a.updated || 0))
                    // looks like a search field; opens the browser, which searches and deletes
                    header: Item {
                        width: arts.width
                        height: arts.count > 0 ? 50 : 0
                        visible: arts.count > 0
                        Rectangle {
                            anchors.fill: parent
                            anchors.margins: 8
                            anchors.leftMargin: 14
                            anchors.rightMargin: 14
                            radius: Math.max(Ui.smallRadius, 3)
                            color: Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.55)
                            border.color: bh.hovered ? Qt.rgba(Ui.lineBase.r, Ui.lineBase.g, Ui.lineBase.b, 0.95) : Ui.line
                            Behavior on border.color { ColorAnimation { duration: Ui.fast } }
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 11
                                anchors.rightMargin: 11
                                spacing: 8
                                Icon { name: "search"; size: 14; color: bh.hovered ? Ui.accent : Ui.muted }
                                Text {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    text: qsTr("Search and delete artifacts")
                                    color: bh.hovered ? Ui.text : Ui.muted
                                    font.pixelSize: Ui.fontBody
                                    elide: Text.ElideRight
                                }
                                Text { textFormat: Text.PlainText; text: "Ctrl+Shift+F"; color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
                            }
                            HoverHandler { id: bh; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: ins.browseArtifacts() }
                        }
                    }
                    delegate: Rectangle {
                        required property var modelData
                        objectName: "artifactRow"
                        width: arts.width
                        height: 52
                        color: ah.hovered ? Ui.selection : "transparent"
                        Behavior on color { ColorAnimation { duration: Ui.fast } }
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 14
                            anchors.rightMargin: 14
                            spacing: 10
                            Rectangle {
                                implicitWidth: 30; implicitHeight: 30
                                radius: Math.max(Ui.smallRadius, 7)
                                color: Ui.accentSoft
                                Icon { anchors.centerIn: parent; name: Ui.artifactIcon(modelData.kind); size: 15; color: Ui.accent }
                            }
                            Column {
                                Layout.fillWidth: true
                                spacing: 2
                                Text { width: parent.width; text: modelData.title; color: Ui.strong; font.pixelSize: Ui.fontBody; elide: Text.ElideRight; textFormat: Text.PlainText }
                                Text {
                                    textFormat: Text.PlainText
                                    text: qsTr("%1 · v%2").arg(modelData.kind).arg(modelData.version)
                                    color: Ui.muted; font.pixelSize: Ui.fontSmall
                                }
                            }
                        }
                        HoverHandler { id: ah; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: backend.openArtifact(modelData.id, 0, false, true) }
                    }
                    Text {
                        textFormat: Text.PlainText
                        anchors.centerIn: parent
                        width: parent.width - 48
                        visible: arts.count === 0
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        text: qsTr("No artifacts yet. Agents create them for plans, docs and diagrams; ask for one, e.g. “write the plan as an artifact”.")
                        color: Ui.muted
                        font.pixelSize: Ui.fontBody
                    }
                }
            }
            MemoryView { visible: ins.visible && ins.shownTab === "memory"; onOpenFile: (path) => ins.openMemory(path); onNewNote: ins.newMemoryNote() }
            SkillsEditor { visible: ins.visible && ins.shownTab === "skills"; onUseSkill: (name) => ins.useSkill(name) }
            PullsPanel { visible: ins.visible && ins.shownTab === "pulls" }
        }
    }

    MouseArea { // over the content's edge: a few pixels of the panel, above what's there
        id: grip
        objectName: "inspectorGrip"
        anchors.left: parent.left // (mirrored: the right, still the chat's side)
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 6
        z: 10
        hoverEnabled: true
        cursorShape: Qt.SplitHCursor
        preventStealing: true
        // from where it was pressed: the width follows the pointer, whatever the window does
        property real startX: 0
        property real startWidth: 0
        readonly property int dir: Qt.application.layoutDirection === Qt.RightToLeft ? -1 : 1
        onPressed: (m) => { startX = mapToItem(null, m.x, 0).x; startWidth = ins.width }
        onPositionChanged: (m) => { if (pressed) ins.resizeTo(startWidth + (startX - mapToItem(null, m.x, 0).x) * dir) }
        onReleased: ins.resizeDone()
        onDoubleClicked: ins.resetWidth()
        ToolTip.visible: containsMouse && !pressed
        ToolTip.text: qsTr("Drag to resize; double-click for the default width")
        ToolTip.delay: 900
    }
}
