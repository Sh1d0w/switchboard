import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Settings: a panel with its sections listed on the left and the open one on the right,
// each with its own scroll. The sections keep their numbers (openTab(i) from elsewhere):
// 0 Models, 1 Connections, 2 Usage, 3 Server, 4 Machines, 5 Chat, 6 Backups, 7 Web search.
// Every page stays made while the panel is, so what's typed in one survives a visit to
// another; a page loads what it shows when it's opened.
Popup {
    id: dlg
    property int tab: 0
    // the sections in the order the list shows them, under their group's name
    readonly property var sections: [
        { group: qsTr("Agents") },
        { tab: 0, icon: "bot", name: qsTr("Models"), blurb: qsTr("Model providers, the models agents use, the advisor and memory search.") },
        { tab: 1, icon: "plug", name: qsTr("Connections"), blurb: qsTr("Git hosts, outside tools, and which repositories projects may use.") },
        { tab: 7, icon: "globe", name: qsTr("Web search"), blurb: qsTr("How agents search the web. Only the search words leave this server.") },
        { tab: 5, icon: "messages-square", name: qsTr("Chat"), blurb: qsTr("How chats look, and how long archived ones are kept.") },
        { group: qsTr("Server") },
        { tab: 3, icon: "server", name: qsTr("Server"), blurb: qsTr("The server this app works with, and its version.") },
        { tab: 4, icon: "cpu", name: qsTr("Machines"), blurb: qsTr("The computers chats run on.") },
        { tab: 6, icon: "cloud-upload", name: qsTr("Backups"), blurb: qsTr("Encrypted backups of everything on this server, to storage you own.") },
        { tab: 2, icon: "gauge", name: qsTr("Usage"), blurb: qsTr("Tokens and cost per project and model.") }
    ]
    readonly property var current: sections.find(s => s.tab === tab) || sections[1]

    // what a page loads when it's opened
    function loadTab(i) {
        tab = i
        modelsPane.err = usagePane.err = serverPane.err = chatPane.err = "" // (an old error isn't news)
        if (i === 0) { modelsPane.loadMemSearch(); modelsPane.loadAdvisor() }
        if (i === 1) connectionsPane.loadPolicy() // (the repository policy)
        if (i === 2) usagePane.load()
        if (i === 3) backend.loadServer()
        if (i === 5) chatPane.loadRetention()
        if (i === 7) webSearchPane.load()
    }
    function openTab(i) { backend.loadConnections(); loadTab(i); open() }
    // a section opened on one of its parts (Connections: "git", "tools", "repos")
    function openPart(i, part) { if (i === 1) connectionsPane.part = part; openTab(i) }

    anchors.centerIn: Overlay.overlay
    width: Math.min(980, (parent ? parent.width : 1000) - 80)
    height: Math.min(740, (parent ? parent.height : 800) - 80)
    // narrow: the list shows only its icons
    readonly property bool compact: width < 780
    modal: true
    padding: 0
    closePolicy: Popup.CloseOnEscape
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.5) }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
        NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: Ui.slow; easing.type: Easing.OutCubic }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
    background: Rectangle { color: Ui.raised; radius: Math.max(Ui.radius, 10); border.color: Ui.line }

    // One section's page: its own scroll, and a soft entrance when it's opened.
    component Page: ScrollView {
        id: page
        property bool current: false
        default property alias content: col.data
        function scrollToTop() { ScrollBar.vertical.position = 0 }
        function scrollToEnd() { ScrollBar.vertical.position = 1 - ScrollBar.vertical.size }
        anchors.fill: parent
        visible: current
        clip: true
        contentWidth: availableWidth
        contentHeight: col.implicitHeight + 46
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        onCurrentChanged: if (current) { scrollToTop(); enter.restart() }
        transform: Translate { id: shift }
        ParallelAnimation {
            id: enter
            NumberAnimation { target: page; property: "opacity"; from: 0; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
            NumberAnimation { target: shift; property: "y"; from: 8; to: 0; duration: Ui.slow; easing.type: Easing.OutCubic }
        }
        ColumnLayout {
            id: col
            x: 32
            y: 14
            width: page.availableWidth - 64
            spacing: 28
        }
    }

    contentItem: RowLayout {
        spacing: 0

        // ===== the sections =====
        Rectangle {
            id: nav
            Layout.fillHeight: true
            Layout.preferredWidth: dlg.compact ? 60 : 214
            color: Qt.tint(Ui.raised, Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.4))
            radius: Math.max(Ui.radius, 10)
            Behavior on Layout.preferredWidth { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
            Rectangle { // square on the side that meets the page
                anchors.right: parent.right
                width: parent.radius; height: parent.height
                color: parent.color
            }
            Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Ui.line }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                anchors.topMargin: 20
                spacing: 0
                RowLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: dlg.compact ? 0 : 8
                    Layout.bottomMargin: 18
                    spacing: 8
                    Icon { visible: dlg.compact; Layout.alignment: Qt.AlignHCenter; Layout.fillWidth: true; name: "settings"; size: 18; color: Ui.strong; fillMode: Image.Pad }
                    Text {
                        visible: !dlg.compact
                        textFormat: Text.PlainText
                        text: qsTr("Settings")
                        color: Ui.strong
                        font.pixelSize: Ui.fontLarge + 1
                        font.weight: Font.DemiBold
                    }
                }
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Rectangle { // the open section's highlight, sliding to it
                        id: hl
                        property Item target: null
                        visible: target !== null
                        x: 0
                        y: target ? target.y : 0
                        width: parent.width
                        height: target ? target.height : 0
                        radius: Math.max(Ui.smallRadius, 7)
                        color: Ui.accentSoft
                        Behavior on y { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                        Rectangle { // the edge mark
                            x: 0; width: 3; radius: 1.5
                            y: 8; height: parent.height - 16
                            color: Ui.accent
                        }
                    }
                    Column {
                        id: navCol
                        width: parent.width
                        spacing: 2
                        Repeater {
                            model: dlg.sections
                            delegate: Item {
                                id: entry
                                required property var modelData
                                required property int index
                                readonly property bool isGroup: modelData.group !== undefined
                                readonly property bool on: !isGroup && dlg.tab === modelData.tab
                                width: navCol.width
                                height: isGroup ? (dlg.compact ? (index > 0 ? 14 : 0) : (index > 0 ? 34 : 22)) : 34
                                onOnChanged: if (on) hl.target = entry
                                Component.onCompleted: if (on) hl.target = entry
                                Text { // a group's name
                                    visible: entry.isGroup && !dlg.compact
                                    anchors.left: parent.left; anchors.leftMargin: 10
                                    anchors.bottom: parent.bottom; anchors.bottomMargin: 6
                                    textFormat: Text.PlainText
                                    text: entry.isGroup ? entry.modelData.group : ""
                                    color: Ui.muted
                                    font.pixelSize: Ui.fontSmall
                                    font.weight: Font.DemiBold
                                    font.letterSpacing: 0.4
                                }
                                Rectangle { // hover wash
                                    visible: !entry.isGroup
                                    anchors.fill: parent
                                    radius: hl.radius
                                    color: Ui.selection
                                    opacity: navHover.hovered && !entry.on ? 0.7 : 0
                                    Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                                }
                                RowLayout {
                                    visible: !entry.isGroup
                                    anchors.fill: parent
                                    anchors.leftMargin: dlg.compact ? 0 : 12
                                    anchors.rightMargin: 8
                                    spacing: 10
                                    Icon {
                                        Layout.alignment: dlg.compact ? Qt.AlignHCenter : Qt.AlignVCenter
                                        Layout.fillWidth: dlg.compact
                                        fillMode: Image.Pad
                                        name: entry.isGroup ? "" : entry.modelData.icon
                                        size: 16
                                        color: entry.on ? Ui.accent : navHover.hovered ? Ui.strong : Ui.text
                                    }
                                    Text {
                                        visible: !dlg.compact
                                        Layout.fillWidth: true
                                        textFormat: Text.PlainText
                                        text: entry.isGroup ? "" : entry.modelData.name
                                        color: entry.on ? Ui.strong : navHover.hovered ? Ui.strong : Ui.text
                                        font.pixelSize: Ui.fontBody
                                        font.weight: entry.on ? Font.DemiBold : Font.Normal
                                        elide: Text.ElideRight
                                        Behavior on color { ColorAnimation { duration: Ui.fast } }
                                    }
                                }
                                HoverHandler { id: navHover; enabled: !entry.isGroup; cursorShape: Qt.PointingHandCursor }
                                TapHandler { enabled: !entry.isGroup; onTapped: if (!entry.on) dlg.loadTab(entry.modelData.tab) }
                                ToolTip.visible: dlg.compact && navHover.hovered && !entry.isGroup
                                ToolTip.delay: 300
                                ToolTip.text: entry.isGroup ? "" : entry.modelData.name
                            }
                        }
                    }
                }
                Text { // this app's version, out of the way
                    visible: !dlg.compact
                    Layout.leftMargin: 10
                    textFormat: Text.PlainText
                    text: qsTr("Switchboard %1").arg(backend.appVersion)
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }
        }

        // ===== the open section =====
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            RowLayout { // its name, what it's for, and the way out
                Layout.fillWidth: true
                Layout.leftMargin: 32
                Layout.rightMargin: 14
                Layout.topMargin: 16
                Layout.bottomMargin: 14
                spacing: 12
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 8
                    spacing: 4
                    Text {
                        textFormat: Text.PlainText
                        text: dlg.current.name
                        color: Ui.strong
                        font.pixelSize: Ui.fontTitle
                        font.weight: Font.DemiBold
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: dlg.current.blurb
                        color: Ui.muted
                        font.pixelSize: Ui.fontBody
                        wrapMode: Text.Wrap
                    }
                }
                IconButton {
                    Layout.alignment: Qt.AlignTop
                    icon: "x"
                    iconSize: 18
                    implicitWidth: 32
                    implicitHeight: 32
                    tip: qsTr("Close (Esc)")
                    onClicked: dlg.close()
                }
            }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                Page {
                    current: dlg.tab === 0
                    ModelsPane { id: modelsPane; Layout.fillWidth: true; active: dlg.opened && dlg.tab === 0 }
                }
                Page {
                    current: dlg.tab === 1
                    ConnectionsPane { id: connectionsPane; objectName: "connectionsPane"; Layout.fillWidth: true }
                }
                Page {
                    current: dlg.tab === 2
                    UsagePane { id: usagePane; Layout.fillWidth: true; onShowModels: dlg.loadTab(0) }
                }
                Page {
                    current: dlg.tab === 3
                    ServerPane { id: serverPane; Layout.fillWidth: true }
                }
                Page {
                    id: machinesPage
                    current: dlg.tab === 4
                    MachinesPane {
                        id: machinesPane
                        Layout.fillWidth: true
                        // the setup's progress comes into view as it starts
                        onSettingUpChanged: if (settingUp) Qt.callLater(machinesPage.scrollToEnd)
                    }
                }
                Page {
                    current: dlg.tab === 5
                    ChatSettingsPane { id: chatPane; Layout.fillWidth: true }
                }
                Page {
                    current: dlg.tab === 6
                    BackupsPane { Layout.fillWidth: true }
                }
                Page {
                    current: dlg.tab === 7
                    WebSearchPane { id: webSearchPane; Layout.fillWidth: true }
                }
            }
        }
    }
}
