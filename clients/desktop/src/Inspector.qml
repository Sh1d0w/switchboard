import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The panel beside the chat: the open chat's changes, the project's artifacts (an artifact
// opens here), its memory, skills and pull requests.
Rectangle {
    id: ins
    property string tab: "changes" // changes | artifacts | memory | skills | pulls
    signal close()
    signal useSkill(string name) // from the Skills tab: "/name " into the composer
    signal browseArtifacts() // the project's Artifacts browser (search, delete)
    signal expandArtifact() // the open artifact, in the large view
    property bool artifactExpanded: false
    color: Ui.sidebar
    clip: true
    readonly property bool artifactOpen: backend.artifact.id !== undefined

    Rectangle { width: 1; height: parent.height; color: Ui.line }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 1
        spacing: 0

        Rectangle { // tabs
            Layout.fillWidth: true
            implicitHeight: 52
            color: "transparent"
            visible: !(ins.tab === "artifacts" && ins.artifactOpen)
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 8
                spacing: 2
                Repeater {
                    model: [
                        { key: "changes", label: qsTr("Changes"), keys: "Ctrl+Shift+D" },
                        { key: "artifacts", label: qsTr("Artifacts"), keys: "Ctrl+Shift+A" },
                        { key: "memory", label: qsTr("Memory"), keys: "Ctrl+Shift+M" },
                        { key: "skills", label: qsTr("Skills"), keys: "Ctrl+Shift+K" },
                        { key: "pulls", label: qsTr("Pull requests"), keys: qsTr("Pull requests (Ctrl+Shift+P)") }
                    ]
                    Rectangle {
                        required property var modelData
                        readonly property bool on: ins.tab === modelData.key
                        implicitWidth: tl.implicitWidth + (ins.width >= 440 ? 24 : 16)
                        implicitHeight: 30
                        radius: Math.max(Ui.smallRadius, 6)
                        color: on ? Ui.selection : th.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
                        Behavior on color { ColorAnimation { duration: Ui.fast } }
                        Text {
                            textFormat: Text.PlainText
                            id: tl
                            anchors.centerIn: parent
                            // (a narrow panel says "PRs")
                            text: (modelData.key === "pulls" && ins.width < 500 ? qsTr("PRs") : modelData.label)
                                  + (modelData.key === "artifacts" && backend.artifacts.length ? "  " + backend.artifacts.length
                                                   : modelData.key === "pulls" && backend.openPulls ? "  " + backend.openPulls : "")
                            color: on ? Ui.strong : Ui.muted
                            font.pixelSize: Ui.fontSmall + 1
                            font.weight: on ? Font.DemiBold : Font.Normal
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
            currentIndex: ["changes", "artifacts", "memory", "skills", "pulls"].indexOf(ins.tab)
            ChangesView { visible: ins.visible && ins.tab === "changes" }
            Item {
                // the project's artifacts, newest first; one opens in place
                ListView {
                    id: arts
                    anchors.fill: parent
                    visible: !ins.artifactOpen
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
                        TapHandler { onTapped: backend.openArtifact(modelData.id) }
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
                // (hidden while the large view shows it: one copy on screen, one editor)
                ArtifactPanel { anchors.fill: parent; visible: ins.artifactOpen && !ins.artifactExpanded; onExpandRequested: ins.expandArtifact() }
            }
            MemoryView { visible: ins.visible && ins.tab === "memory" }
            SkillsEditor { visible: ins.visible && ins.tab === "skills"; onUseSkill: (name) => ins.useSkill(name) }
            PullsPanel { visible: ins.visible && ins.tab === "pulls" }
        }
    }
}
