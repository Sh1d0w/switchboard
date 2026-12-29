import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import Switchboard

// One item in a list card (a machine, a provider's model, a stored backup): something
// leading (an icon tile, a light), a title with badges and a subtitle, then fixed-width
// columns: meta, actions and trailing. Rows of a list give the columns the same widths,
// so they line up; a header row (header: true) names them. What's in the default slot
// shows under the row (an editor that opens in place).
//   SettingsListRow { title: m.name; subtitle: …; metaWidth: 120; meta: [ … ]; trailingWidth: 64; trailing: [ MiniSwitch { … } ] }
ColumnLayout {
    id: lr
    property string title: ""
    property string subtitle: ""
    property bool mono: false            // the subtitle is an address, a path
    property color subtitleColor: Ui.muted
    property bool subtitleWraps: false   // the subtitle is a sentence to read whole (up to three lines)
    property bool divider: false         // a line above: the rows after the first
    property bool header: false          // column names, small and muted
    property bool compact: false         // one 40 px line: the subtitle follows the title
    property bool clickable: false       // the whole row is a button
    signal clicked()
    property int titleWeight: Font.DemiBold
    property int inset: 16
    property int leadingWidth: 0
    property int metaWidth: 0
    property int actionsWidth: 0
    property int trailingWidth: 0
    property alias leading: lead.data
    property alias badges: badgeRow.data
    property alias meta: metaSlot.data
    property alias actions: actSlot.data
    property alias trailing: trailSlot.data
    default property alias details: det.data
    property bool hovered: hover.hovered
    Layout.fillWidth: true
    spacing: 0

    Rectangle { visible: lr.divider; Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
    RowLayout {
        Layout.fillWidth: true
        Layout.leftMargin: lr.inset
        Layout.rightMargin: lr.inset - 4 // (icon buttons carry their own air)
        Layout.topMargin: lr.header ? 9 : lr.compact ? 6 : 12
        Layout.bottomMargin: lr.header ? 7 : lr.compact ? 6 : 12
        Layout.minimumHeight: lr.compact ? 28 : 0
        spacing: 14
        Item {
            id: lead
            visible: lr.leadingWidth > 0
            Layout.preferredWidth: lr.leadingWidth
            Layout.preferredHeight: childrenRect.height
            Layout.alignment: Qt.AlignVCenter
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignVCenter
            spacing: 3
            Item { // the title, then its badges, which go under it when they leave it no room (no layout: it sizes from the row's width)
                id: titleRow
                Layout.fillWidth: true
                readonly property bool stacked: !lr.compact && width > 0 && badgeRow.implicitWidth > 0 && width < Math.min(titleText.implicitWidth, 96) + 8 + badgeRow.implicitWidth
                implicitHeight: stacked ? titleText.implicitHeight + 4 + badgeRow.implicitHeight : Math.max(titleText.implicitHeight, badgeRow.implicitHeight)
                Text {
                    id: titleText
                    y: titleRow.stacked ? 0 : (parent.height - height) / 2
                    width: Math.min(implicitWidth, titleRow.width - (badgeRow.implicitWidth > 0 && !titleRow.stacked ? badgeRow.implicitWidth + 8 : 0) - (inlineSub.visible ? Math.min(inlineSub.implicitWidth, 80) + 8 : 0))
                    textFormat: Text.PlainText
                    text: lr.title
                    elide: Text.ElideRight
                    color: lr.header ? Ui.muted : Ui.strong
                    font.pixelSize: lr.header ? Ui.fontSmall : Ui.fontBody
                    font.weight: lr.header ? Font.Medium : lr.titleWeight
                }
                Text {
                    id: inlineSub
                    visible: lr.compact && text !== ""
                    x: titleText.width + 8
                    width: Math.max(0, Math.min(implicitWidth, titleRow.width - x - (badgeRow.implicitWidth > 0 ? badgeRow.implicitWidth + 8 : 0)))
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: lr.subtitle
                    color: lr.subtitleColor
                    font.pixelSize: Ui.fontSmall
                    font.family: lr.mono ? Ui.mono : Qt.application.font.family
                    elide: Text.ElideRight
                    HoverHandler { id: inlineSubHover }
                    Tip.shown: (inlineSubHover.hovered || lr.activeFocus && Ui.showsFocus) && inlineSub.truncated
                    Tip.text: lr.subtitle
                }
                Rectangle { // a clickable row's focus ring, round its words (the layouts leave no room for one round the row)
                    x: -4; y: -3
                    width: (badgeRow.implicitWidth > 0 ? Math.max(titleText.width, badgeRow.x + badgeRow.implicitWidth) : inlineSub.visible ? inlineSub.x + inlineSub.width : titleText.width) + 8
                    height: parent.height + 6
                    radius: height / 2
                    color: "transparent"; border.width: 2; border.color: Ui.accent
                    visible: lr.clickable && lr.activeFocus
                }
                Row {
                    id: badgeRow
                    x: titleRow.stacked ? 0 : inlineSub.visible ? inlineSub.x + inlineSub.width + 8 : titleText.width + 8
                    y: titleRow.stacked ? titleText.implicitHeight + 4 : (parent.height - height) / 2
                    spacing: 6
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                Layout.preferredWidth: lr.subtitleWraps ? 1 : -1 // (a long one would squeeze the columns out of line)
                visible: text !== "" && !lr.compact
                text: lr.subtitle
                color: lr.subtitleColor
                font.pixelSize: lr.mono ? Ui.fontSmall : Ui.fontBody
                font.family: lr.mono ? Ui.mono : Qt.application.font.family
                elide: lr.mono ? Text.ElideMiddle : Text.ElideRight
                wrapMode: lr.subtitleWraps ? Text.WordWrap : Text.NoWrap
                maximumLineCount: lr.subtitleWraps ? 3 : 1
            }
        }
        RowLayout {
            id: metaSlot
            visible: lr.metaWidth > 0
            Layout.preferredWidth: lr.metaWidth
            Layout.maximumWidth: lr.metaWidth
            Layout.alignment: Qt.AlignVCenter
            spacing: 6
        }
        RowLayout {
            id: actSlot
            visible: lr.actionsWidth > 0
            Layout.preferredWidth: lr.actionsWidth
            Layout.maximumWidth: lr.actionsWidth
            Layout.alignment: Qt.AlignVCenter
            spacing: 2
            Item { Layout.fillWidth: true }
        }
        RowLayout {
            id: trailSlot
            visible: lr.trailingWidth > 0
            Layout.preferredWidth: lr.trailingWidth
            Layout.maximumWidth: lr.trailingWidth
            Layout.alignment: Qt.AlignVCenter
            spacing: 6
            Item { Layout.fillWidth: true }
        }
    }
    ColumnLayout {
        id: det
        Layout.fillWidth: true
        Layout.leftMargin: lr.inset
        Layout.rightMargin: lr.inset
        Layout.bottomMargin: visibleChildren.length > 0 ? 14 : 0
        spacing: 10
    }
    HoverHandler { id: hover; cursorShape: lr.clickable ? Qt.PointingHandCursor : Qt.ArrowCursor }
    TapHandler { enabled: lr.clickable; onTapped: lr.clicked() }
    activeFocusOnTab: lr.clickable
    Accessible.role: lr.clickable ? Accessible.Button : Accessible.NoRole
    Accessible.name: lr.clickable ? lr.title : ""
    Accessible.onPressAction: if (lr.clickable) lr.clicked()
    Keys.onSpacePressed: if (lr.clickable) lr.clicked()
    Keys.onReturnPressed: if (lr.clickable) lr.clicked()
}
