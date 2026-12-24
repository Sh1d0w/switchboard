import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The section list on the left of a sectioned panel (Settings, Project settings): groups
// with their name, then sections with an icon; a highlight slides to the open one. Compact,
// it's a rail of icons (names in tooltips). What's above the list (a title) and below it
// (a version) are the panel's own: header and footer.
// (square: a footer under it takes the frame's round corner)
//   PanelNav { sections: [{ group: qsTr("Agents") }, { key: 0, icon: "bot", name: qsTr("Models") }]; current: dlg.tab; onPicked: (k) => dlg.loadTab(k) }
// A section can be hidden (visible: false), drawn as destructive (danger: true), or marked
// with a dot (marks: { key: true }: unsaved changes there).
Rectangle {
    id: nav
    property var sections: []
    property var current
    property bool compact: false
    property var marks: ({})
    property bool square: false
    default property alias header: head.data
    property alias footer: foot.data
    signal picked(var key)
    implicitWidth: compact ? 60 : 214
    // one Tab stop: Up and Down open the section beside it
    function step(d) {
        const list = sections.filter(s => s.group === undefined && s.visible !== false)
        const to = list[list.findIndex(s => s.key === current) + d]
        if (to) picked(to.key)
    }
    activeFocusOnTab: true
    Keys.onUpPressed: step(-1)
    Keys.onDownPressed: step(1)
    color: Qt.tint(Ui.raised, Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.4))
    bottomLeftRadius: square ? 0 : Ui.modalRadius
    Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Ui.line }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 0
        ColumnLayout {
            id: head
            visible: children.length > 0
            Layout.fillWidth: true
            Layout.leftMargin: nav.compact ? 0 : 8
            Layout.bottomMargin: 18
            spacing: 2
        }
        Flickable { // (a short window: it scrolls)
            id: view
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentHeight: navCol.height
            clip: true
            interactive: contentHeight > height
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            function show(item) { if (item) contentY = Math.max(0, Math.min(Math.max(0, contentHeight - height), item.y < contentY ? item.y - 24 : item.y + item.height > contentY + height ? item.y + item.height - height : contentY)) }
            onHeightChanged: { contentY = 0; show(hl.target) }
            onContentHeightChanged: { contentY = 0; show(hl.target) }
            Rectangle { // the open section's highlight, sliding to it
                id: hl
                property Item target: null
                onTargetChanged: Qt.callLater(view.show, target)
                readonly property color tint: target && target.danger ? Ui.bad : Ui.accent
                visible: target !== null
                x: 0
                y: target ? target.y : 0
                width: view.width
                height: target ? target.height : 0
                radius: Math.max(Ui.smallRadius, 7)
                color: Qt.rgba(tint.r, tint.g, tint.b, 0.14)
                Behavior on y { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                Behavior on color { ColorAnimation { duration: Ui.normal } }
                FocusRing { target: nav; inset: true; corner: hl.radius }
                Rectangle { // the edge mark
                    x: 0; width: 3; radius: 1.5
                    y: 8; height: parent.height - 16
                    color: hl.tint
                }
            }
            Column {
                id: navCol
                width: view.width
                spacing: 2
                Repeater {
                    model: nav.sections
                    delegate: Item {
                        id: entry
                        required property var modelData
                        required property int index
                        readonly property bool isGroup: modelData.group !== undefined
                        readonly property bool shown: modelData.visible !== false
                        readonly property bool danger: !isGroup && modelData.danger === true
                        readonly property bool on: !isGroup && shown && nav.current === modelData.key
                        readonly property bool marked: !isGroup && !!nav.marks[modelData.key]
                        readonly property color ink: danger ? Ui.bad : Ui.accent
                        visible: shown
                        width: navCol.width
                        height: !shown ? 0 : isGroup ? (nav.compact ? (index > 0 ? 14 : 0) : (index > 0 ? 34 : 22)) : 34
                        onOnChanged: if (on) hl.target = entry
                        Component.onCompleted: if (on) hl.target = entry
                        Text { // a group's name
                            visible: entry.isGroup && !nav.compact
                            anchors.left: parent.left; anchors.leftMargin: 10
                            anchors.bottom: parent.bottom; anchors.bottomMargin: 6
                            textFormat: Text.PlainText
                            text: entry.isGroup ? entry.modelData.group : ""
                            color: Ui.secondary
                            font.pixelSize: Ui.fontSmall
                            font.weight: Font.DemiBold
                        }
                        Rectangle { // hover wash
                            visible: !entry.isGroup
                            anchors.fill: parent
                            radius: hl.radius
                            color: Ui.lit
                            opacity: navHover.hovered && !entry.on ? 1 : 0
                            Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                        }
                        RowLayout {
                            visible: !entry.isGroup
                            anchors.fill: parent
                            anchors.leftMargin: nav.compact ? 0 : 12
                            anchors.rightMargin: 8
                            spacing: 10
                            Icon {
                                Layout.alignment: nav.compact ? Qt.AlignHCenter : Qt.AlignVCenter
                                Layout.fillWidth: nav.compact
                                fillMode: Image.Pad
                                name: entry.isGroup ? "" : entry.modelData.icon
                                size: 16
                                color: entry.on ? entry.ink : entry.danger && navHover.hovered ? Ui.bad : navHover.hovered ? Ui.strong : Ui.text
                            }
                            Text {
                                visible: !nav.compact
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: entry.isGroup ? "" : entry.modelData.name
                                color: entry.on || navHover.hovered ? (entry.danger ? Ui.bad : Ui.strong) : Ui.text
                                font.pixelSize: Ui.fontBody
                                font.weight: entry.on ? Font.DemiBold : Font.Normal
                                elide: Text.ElideRight
                                Behavior on color { ColorAnimation { duration: Ui.fast } }
                            }
                            Rectangle { // marked (unsaved changes there)
                                visible: !nav.compact && (entry.marked || opacity > 0)
                                implicitWidth: 6; implicitHeight: 6; radius: 3
                                color: Ui.accent
                                opacity: entry.marked ? 1 : 0
                                scale: entry.marked ? 1 : 0.3
                                Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                                Behavior on scale { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutBack } }
                            }
                        }
                        Rectangle { // compact: the mark on the icon's corner
                            visible: nav.compact && entry.marked
                            x: parent.width / 2 + 6; y: 7
                            width: 6; height: 6; radius: 3
                            color: Ui.accent
                        }
                        HoverHandler { id: navHover; enabled: !entry.isGroup; cursorShape: Qt.PointingHandCursor }
                        TapHandler { enabled: !entry.isGroup; onTapped: if (!entry.on) nav.picked(entry.modelData.key) }
                        ToolTip.visible: nav.compact && navHover.hovered && !entry.isGroup
                        ToolTip.delay: 300
                        ToolTip.text: entry.isGroup ? "" : entry.modelData.name
                    }
                }
            }
        }
        ColumnLayout {
            id: foot
            visible: children.length > 0
            Layout.fillWidth: true
            Layout.topMargin: 8
            spacing: 0
        }
    }
}
