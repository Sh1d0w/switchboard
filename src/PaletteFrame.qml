import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The frame Ctrl+E and Ctrl+P share (ModelPicker's look): a filter, a list grouped by
// `group`, the key hints. Its top edge stays put while the list shrinks, so typing never
// moves the box. The palette that uses it gives the rows, their delegate and the section's.
Popup {
    id: pal
    parent: Overlay.overlay
    width: Math.min(640, (parent ? parent.width : 640) - 48)
    x: ((parent ? parent.width : width) - width) / 2
    y: Math.min(96, Math.max(24, ((parent ? parent.height : 0) - implicitHeight) / 2))
    height: Math.min(implicitHeight, (parent ? parent.height : implicitHeight) - y - 24)
    modal: true
    focus: true
    padding: 0
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45); Behavior on opacity { NumberAnimation { duration: Ui.normal } } }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
        NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
    background: Rectangle { color: Ui.raised; radius: Math.max(Ui.radius, 8); border.color: Ui.line }

    property string placeholder: ""
    property string keyHint: ""      // the key that opens it, in the field
    property string enterLabel: qsTr("Open")
    property string countText: ""    // the footer's right side
    property string emptyTitle: ""
    property string emptyText: ""
    property var rows: []
    property int startIndex: 0       // the row selected on opening
    property Component delegate
    property Component sectionDelegate
    property Component header        // above the filter (Ctrl+P's scope)
    readonly property alias query: filter.text
    readonly property alias list: list
    readonly property var current: rows[list.currentIndex] || null
    signal chosen(var row)
    // (asked to show: unlike visible, false as soon as it starts closing)
    property bool shown: false
    // (reset and focused before the enter transition: keys typed while it fades in count)
    onAboutToShow: {
        shown = true
        filter.text = ""
        list.currentIndex = Math.max(0, Math.min(rows.length - 1, startIndex))
        list.positionViewAtIndex(list.currentIndex, ListView.Contain)
        filter.forceActiveFocus()
    }
    onAboutToHide: shown = false
    onOpened: if (!filter.activeFocus) filter.forceActiveFocus()
    onRowsChanged: if (opened && filter.text !== "") list.currentIndex = 0 // (filtered: its first match)
    // (chosen once it has closed: a view it opens keeps the focus the closing popup gives back)
    property var picked: null
    onClosed: if (picked) { const r = picked; picked = null; chosen(r) }
    function choose(i) {
        const r = rows[i]
        if (!r) return
        picked = r
        close()
    }
    // the text with the query's first match in the accent (for a StyledText label)
    function mark(text, q) {
        const esc = s => s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
        const t = String(text || "")
        const i = q === "" ? -1 : t.toLowerCase().indexOf(q.toLowerCase())
        if (i < 0) return esc(t)
        return esc(t.slice(0, i)) + "<font color=\"" + Ui.accent + "\"><b>" + esc(t.slice(i, i + q.length)) + "</b></font>" + esc(t.slice(i + q.length))
    }

    contentItem: ColumnLayout {
        spacing: 0
        Loader {
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            Layout.topMargin: 14
            active: pal.header !== null
            visible: active
            sourceComponent: pal.header
        }
        Field {
            id: filter
            objectName: "paletteFilter"
            focus: true
            Layout.fillWidth: true
            Layout.margins: 14
            Layout.topMargin: pal.header ? 10 : 14
            Layout.bottomMargin: 6
            implicitHeight: 38
            leftPadding: 34
            rightPadding: hintCap.width + 16
            font.pixelSize: Ui.fontBody + 1
            placeholderText: pal.placeholder
            Icon { x: 11; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 16; color: Ui.muted }
            KeyCap { id: hintCap; visible: pal.keyHint !== ""; anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; text: pal.keyHint; tint: Ui.muted; pixelSize: Ui.fontSmall - 1 }
            Keys.onDownPressed: list.currentIndex = Math.min(pal.rows.length - 1, list.currentIndex + 1)
            Keys.onUpPressed: list.currentIndex = Math.max(0, list.currentIndex - 1)
            Keys.onPressed: (e) => {
                if (e.key === Qt.Key_PageDown) { list.currentIndex = Math.min(pal.rows.length - 1, list.currentIndex + 8); e.accepted = true }
                else if (e.key === Qt.Key_PageUp) { list.currentIndex = Math.max(0, list.currentIndex - 8); e.accepted = true }
            }
            onAccepted: pal.choose(list.currentIndex)
        }
        ListView {
            id: list
            objectName: "paletteList"
            visible: pal.rows.length > 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 6
            Layout.rightMargin: 6
            Layout.bottomMargin: 6
            implicitHeight: contentHeight
            Layout.preferredHeight: contentHeight
            Layout.maximumHeight: 560
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: pal.rows
            delegate: pal.delegate
            currentIndex: 0
            highlightMoveDuration: 0
            highlight: Rectangle {
                color: Ui.selection
                radius: Math.max(Ui.smallRadius, 6)
                Rectangle { x: 0; anchors.verticalCenter: parent.verticalCenter; width: 3; height: parent.height - 18; radius: 1.5; color: Ui.accent }
            }
            section.property: "group"
            section.delegate: pal.sectionDelegate
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
        }
        Column { // nothing matches
            objectName: "paletteEmpty"
            visible: pal.rows.length === 0
            Layout.fillWidth: true
            Layout.topMargin: 22
            Layout.bottomMargin: 24
            spacing: 8
            Icon { anchors.horizontalCenter: parent.horizontalCenter; name: "search"; size: 22; color: Ui.muted }
            Text {
                width: parent.width - 56
                anchors.horizontalCenter: parent.horizontalCenter
                horizontalAlignment: Text.AlignHCenter
                textFormat: Text.PlainText
                text: pal.emptyTitle
                color: Ui.strong
                font.pixelSize: Ui.fontBody + 1
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
            }
            Text {
                visible: pal.emptyText !== ""
                width: Math.min(420, parent.width - 56)
                anchors.horizontalCenter: parent.horizontalCenter
                horizontalAlignment: Text.AlignHCenter
                textFormat: Text.PlainText
                text: pal.emptyText
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
                lineHeight: 1.2
                wrapMode: Text.Wrap
            }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
        RowLayout { // the keys
            Layout.fillWidth: true
            Layout.leftMargin: 14
            Layout.rightMargin: 14
            Layout.topMargin: 8
            Layout.bottomMargin: 9
            spacing: 14
            component Hint: Row {
                property alias caps: capRow.data
                property string label: ""
                spacing: 5
                Row { id: capRow; spacing: 3; anchors.verticalCenter: parent.verticalCenter }
                Text { anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText; text: parent.label; color: Ui.muted; font.pixelSize: Ui.fontSmall }
            }
            Hint {
                visible: pal.rows.length > 0
                label: qsTr("Move")
                caps: [KeyCap { text: ""; icon: "arrow-up"; tint: Ui.strong; pixelSize: Ui.fontSmall - 1 }, KeyCap { text: ""; icon: "arrow-down"; tint: Ui.strong; pixelSize: Ui.fontSmall - 1 }]
            }
            Hint {
                visible: pal.rows.length > 0
                label: pal.enterLabel
                caps: [KeyCap { text: ""; icon: "corner-down-left"; tint: Ui.strong; pixelSize: Ui.fontSmall - 1 }]
            }
            Hint { label: qsTr("Close"); caps: [KeyCap { text: "Esc"; tint: Ui.strong; pixelSize: Ui.fontSmall - 1 }] }
            Item { Layout.fillWidth: true }
            Text {
                objectName: "paletteCount"
                visible: pal.countText !== ""
                textFormat: Text.PlainText
                text: pal.countText
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
            }
        }
    }
}
