import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Switchboard

// A section of the coordinator's Overview panel (OverviewPanel.qml): a rule, a header (a tinted
// tile, the title, a count badge, a link at the far end) and its rows, or one quiet line when it
// has none (the header then shows no badge and no link). Rows come and go with a fade and move
// to their new place.
//   GlanceSection { title: qsTr("Agents"); icon: "bot"; tint: Ui.accent; count: 3
//                   linkText: qsTr("Show all"); onLinkClicked: …
//                   Repeater { model: …; delegate: GlanceRow { width: parent.width } } }
Item {
    id: sec
    property string title: ""
    property string icon: ""
    property color tint: Ui.accent
    property int count: 0
    property string badge: String(count) // (words in the count's place: "3 new")
    property string linkText: ""
    property string linkIcon: "arrow-right"
    property string linkTip: ""
    property bool empty: false
    property string emptyText: ""
    property string emptyIcon: "circle-dashed"
    property color emptyTint: Ui.muted
    default property alias content: rows.data
    readonly property alias link: linkItem
    signal linkClicked()
    implicitHeight: col.implicitHeight + 4 + 6
    Accessible.role: Accessible.List
    Accessible.name: empty ? title : qsTr("%1, %2").arg(title).arg(count)

    Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; height: 1; color: Ui.line }
    ColumnLayout {
        id: col
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        anchors.topMargin: 4; anchors.leftMargin: 8; anchors.rightMargin: 8
        spacing: 0
        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: 34
            Layout.leftMargin: 8; Layout.rightMargin: 8
            spacing: 8
            Rectangle {
                Layout.preferredWidth: 22; Layout.preferredHeight: 22
                radius: Ui.smallRadius
                readonly property color tone: sec.empty ? Ui.muted : sec.tint
                color: Qt.rgba(tone.r, tone.g, tone.b, 0.14)
                Icon { anchors.centerIn: parent; name: sec.icon; size: 13; color: Ui.ink(parent.tone) }
            }
            Text {
                textFormat: Text.PlainText
                text: sec.title
                color: Ui.strong
                font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
            }
            Rectangle {
                objectName: "glanceBadge"
                visible: !sec.empty && sec.badge !== "" && sec.count > 0
                radius: Ui.smallRadius
                color: Qt.rgba(sec.tint.r, sec.tint.g, sec.tint.b, 0.16)
                implicitWidth: Math.max(18, countText.implicitWidth + 10)
                implicitHeight: 18
                Text {
                    id: countText
                    anchors.centerIn: parent
                    textFormat: Text.PlainText
                    text: sec.badge
                    color: Ui.ink(sec.tint)
                    font.pixelSize: Ui.fontSmall; font.family: Ui.mono; font.weight: Font.DemiBold
                }
            }
            Item { Layout.fillWidth: true }
            // the link: a stop for the panel's arrow keys too
            Item {
                id: linkItem
                objectName: "glanceLink"
                readonly property bool glanceStop: visible
                visible: !sec.empty && sec.linkText !== ""
                implicitWidth: linkRow.implicitWidth + 8
                implicitHeight: 24
                activeFocusOnTab: false
                Accessible.role: Accessible.Link
                Accessible.name: sec.linkText
                Accessible.onPressAction: sec.linkClicked()
                Keys.onReturnPressed: sec.linkClicked()
                Keys.onEnterPressed: sec.linkClicked()
                Keys.onSpacePressed: sec.linkClicked()
                Rectangle {
                    anchors.fill: parent
                    visible: linkItem.activeFocus
                    radius: Ui.smallRadius
                    color: "transparent"
                    border.width: 2
                    border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.75)
                }
                Row {
                    id: linkRow
                    anchors.centerIn: parent
                    spacing: 4
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: sec.linkText
                        color: linkHover.hovered || linkItem.activeFocus ? Ui.strong : Ui.muted
                        font.pixelSize: Ui.fontSmall
                        Behavior on color { ColorAnimation { duration: Ui.fast } }
                    }
                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: sec.linkIcon
                        size: 12
                        color: linkHover.hovered || linkItem.activeFocus ? Ui.strong : Ui.muted
                        mirror: sec.linkIcon === "arrow-right" && Qt.application.layoutDirection === Qt.RightToLeft
                    }
                }
                HoverHandler { id: linkHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: sec.linkClicked() }
                Tip.shown: (linkHover.hovered || linkItem.activeFocus && Ui.showsFocus) && sec.linkTip !== ""
                Tip.text: sec.linkTip
            }
        }
        Column {
            id: rows
            objectName: "glanceRows"
            Layout.fillWidth: true
            visible: !sec.empty
            // (a row that arrives fades in; rows move to their new place)
            add: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.normal } }
            move: Transition { NumberAnimation { property: "y"; duration: Ui.normal; easing.type: Easing.OutCubic } }
        }
        RowLayout {
            objectName: "glanceEmpty"
            visible: sec.empty
            Layout.fillWidth: true
            Layout.leftMargin: 8; Layout.rightMargin: 8
            Layout.topMargin: 2; Layout.bottomMargin: 6
            spacing: 8
            Icon { Layout.alignment: Qt.AlignTop; Layout.topMargin: 1; name: sec.emptyIcon; size: 14; color: Ui.ink(sec.emptyTint) }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: sec.emptyText
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
            }
        }
    }
}
