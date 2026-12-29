import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Switchboard

// The section list on the left of a sectioned panel (Settings, Project settings): groups
// with their name, then sections with an icon; a highlight slides to the open one. What's
// below the list (a version) is the panel's own: footer. With a footer of the frame's under
// it, square leaves the round corner to that. On a page of the main area (Settings) it has the
// page's title over it and the page's own ground; compact, it's a rail of icons, names in tooltips.
//   PanelNav { sections: [{ group: qsTr("Agents") }, { key: 0, icon: "bot", name: qsTr("Models") }]; current: dlg.tab; onPicked: (k) => dlg.loadTab(k) }
// A section can be hidden (visible: false), drawn as destructive (danger: true), or marked
// with a dot (marks: { key: true }: unsaved changes there).
Rectangle {
    id: nav
    property var sections: []
    property var current
    property var marks: ({})
    property bool square: false
    property string pageTitle: ""
    readonly property bool onPage: pageTitle !== ""
    property bool compact: false
    property alias footer: foot.data
    signal picked(var key)
    implicitWidth: compact ? 60 : 214
    readonly property int rowHeight: 30 // (all of them fit with the Save bar under them)
    // one Tab stop: Up and Down open the section beside it
    function step(d) {
        const list = sections.filter(s => s.group === undefined && s.visible !== false)
        const to = list[list.findIndex(s => s.key === current) + d]
        if (to) picked(to.key)
    }
    activeFocusOnTab: true
    Keys.onUpPressed: step(-1)
    Keys.onDownPressed: step(1)
    color: onPage ? Ui.bg : Qt.tint(Ui.raised, Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.4))
    bottomLeftRadius: square || onPage ? 0 : Ui.windowCorner
    Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Ui.line }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        anchors.topMargin: nav.onPage && !nav.compact ? 0 : 12
        spacing: 0
        Text {
            visible: nav.onPage && !nav.compact
            Layout.leftMargin: 12
            Layout.preferredHeight: Ui.pageBar
            verticalAlignment: Text.AlignVCenter
            textFormat: Text.PlainText
            text: nav.pageTitle
            color: Ui.strong
            font.pixelSize: Ui.fontHead
            font.weight: Font.DemiBold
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
                readonly property bool danger: !!target && target.danger
                visible: target !== null
                x: 0
                y: target ? target.y : 0
                width: view.width
                height: target ? target.height : 0
                radius: Ui.rowCorner
                color: danger ? Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.14) : Ui.selection
                Behavior on y { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                Behavior on color { ColorAnimation { duration: Ui.normal } }
                FocusRing { target: nav; inset: true; corner: hl.radius }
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
                        readonly property color ink: danger ? Ui.bad : Ui.strong
                        visible: shown
                        objectName: "panelNavEntry"
                        Accessible.ignored: isGroup
                        Accessible.role: Accessible.PageTab
                        Accessible.name: isGroup ? "" : modelData.name
                        Accessible.selected: on
                        Accessible.onPressAction: pick()
                        function pick() { if (!isGroup && !on) nav.picked(modelData.key) }
                        width: navCol.width
                        height: !shown ? 0 : !isGroup ? nav.rowHeight : nav.compact ? (index > 0 ? 14 : 0) : index > 0 ? nav.rowHeight : 22
                        onOnChanged: if (on) hl.target = entry
                        Component.onCompleted: if (on) hl.target = entry
                        Text { // a group's name
                            visible: entry.isGroup && !nav.compact
                            anchors.left: parent.left; anchors.leftMargin: nav.onPage ? 12 : 10
                            anchors.bottom: parent.bottom; anchors.bottomMargin: 6
                            textFormat: Text.PlainText
                            text: entry.isGroup ? entry.modelData.group : ""
                            color: Ui.muted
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
                            anchors.rightMargin: nav.compact ? 0 : 8
                            spacing: 10
                            Icon {
                                Layout.fillWidth: nav.compact
                                fillMode: Image.Pad
                                name: entry.isGroup ? "" : entry.modelData.icon
                                size: 16
                                color: entry.on ? entry.ink : entry.danger && navHover.hovered ? Ui.bad : navHover.hovered ? Ui.strong : Ui.text
                            }
                            Text {
                                visible: !nav.compact
                                Accessible.ignored: true // (the entry says it)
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
                                implicitWidth: 6; implicitHeight: 6; radius: height / 2
                                color: Ui.accentInk
                                opacity: entry.marked ? 1 : 0
                                scale: entry.marked ? 1 : 0.3
                                Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                                Behavior on scale { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutBack } }
                            }
                        }
                        Tip.shown: nav.compact && navHover.hovered && !entry.isGroup
                        Tip.beside: true
                        Tip.text: entry.isGroup ? "" : entry.modelData.name
                        HoverHandler { id: navHover; enabled: !entry.isGroup; cursorShape: Qt.PointingHandCursor }
                        TapHandler { enabled: !entry.isGroup; onTapped: entry.pick() }
                    }
                }
            }
        }
        ColumnLayout {
            id: foot
            visible: children.length > 0 && !nav.compact
            Layout.fillWidth: true
            Layout.topMargin: 8
            spacing: 0
        }
    }
}
