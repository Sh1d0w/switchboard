import QtQuick
import QtQuick.Controls.Basic as B

// A choice from a list, styled like Field: same height, line and focus, and a list that
// opens below it.
B.ComboBox {
    id: c
    // effort levels, one per row in this order ("" first: Default): each row, and the closed
    // box, show its EffortMeter
    property var meterKeys: null
    // optional, parallel to the model: each row shows its number at the right — the Changes
    // view's repo picker (its rows are the repositories the chat changed)
    property var counts: null
    // optional, parallel to the model: each row's display text, so the popup can open wide
    // enough for the longest name (the model itself doesn't come back as a readable array)
    property var rows: null
    FontMetrics { id: rowFm; font.pixelSize: Ui.fontBody }
    FontMetrics { id: countFm; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
    // the widest row's text (plus its count): the popup opens at least that wide so long names
    // don't elide in the list, clamped to the window like everything else
    readonly property real rowWidth: {
        let w = 0
        const list = Array.isArray(c.rows) ? c.rows : []
        for (let i = 0; i < list.length; i++) w = Math.max(w, rowFm.advanceWidth(String(list[i] ?? "")))
        if (c.counts) w += countFm.advanceWidth("00000") + 8
        return w
    }
    // when set, the closed box shows this instead of the current item (a summary of the list)
    property string closedText: ""
    implicitHeight: 34
    leftPadding: 11
    rightPadding: 28
    font.pixelSize: Ui.fontBody
    opacity: enabled ? 1 : 0.5
    Keys.onReturnPressed: (e) => { if (popup.visible) e.accepted = false; else popup.open() } // (as Space does)
    contentItem: Row {
        spacing: 8
        EffortMeter {
            visible: !!c.meterKeys
            anchors.verticalCenter: parent.verticalCenter
            level: c.meterKeys ? c.meterKeys[c.currentIndex] || "" : ""
        }
        Text {
            width: parent.width - (c.meterKeys ? 26 : 0)
            height: parent.height
            textFormat: Text.PlainText
            text: c.closedText !== "" ? c.closedText : c.displayText
            color: Ui.strong
            font: c.font
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
    }
    indicator: Icon {
        x: c.width - width - 10
        y: (c.height - height) / 2
        name: "chevron-down"
        size: 16
        color: hover.hovered || c.popup.visible ? Ui.strong : Ui.muted
        rotation: c.popup.visible ? 180 : 0
        Behavior on rotation { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
    }
    background: Rectangle {
        radius: Math.max(Ui.smallRadius, 3)
        color: hover.hovered && !c.popup.visible ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.55)
        border.width: 1
        border.color: c.popup.visible || c.visualFocus ? Ui.accent : Ui.line
        Behavior on color { ColorAnimation { duration: Ui.fast } }
        HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    }
    delegate: B.ItemDelegate {
        id: d
        required property int index
        required property var modelData
        width: ListView.view ? ListView.view.width : c.width
        height: 30
        leftPadding: 10
        highlighted: c.highlightedIndex === index
        contentItem: Row {
            spacing: 8
            EffortMeter {
                visible: !!c.meterKeys
                anchors.verticalCenter: parent.verticalCenter
                level: c.meterKeys ? c.meterKeys[d.index] || "" : ""
            }
            Text {
                width: parent.width - (c.meterKeys ? 26 : 0) - (countText.visible ? countText.implicitWidth + 8 : 0)
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: c.textRole ? d.modelData[c.textRole] : d.modelData
                color: d.index === c.currentIndex ? Ui.accent : Ui.strong
                font.pixelSize: Ui.fontBody
                elide: Text.ElideRight
            }
            Text {
                id: countText
                visible: !!c.counts && c.counts[d.index] > 0
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: c.counts ? c.counts[d.index] : ""
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
                font.family: Ui.mono
            }
        }
        background: Rectangle {
            radius: Math.max(Ui.smallRadius, 3)
            color: d.highlighted ? Ui.selection : "transparent"
        }
    }
    popup: B.Popup {
        y: c.height + 4
        width: Math.max(c.width, Math.min(c.rowWidth + 46, (c.Window.window ? c.Window.window.width : c.width * 2) - 24))
        implicitHeight: Math.min(list.contentHeight + 10, 300)
        padding: 5
        contentItem: ListView {
            id: list
            clip: true
            model: c.popup.visible ? c.delegateModel : null
            currentIndex: c.highlightedIndex
            boundsBehavior: Flickable.StopAtBounds
            B.ScrollIndicator.vertical: B.ScrollIndicator {}
        }
        background: Rectangle {
            radius: Math.max(Ui.radius, 6)
            color: Ui.raised
            border.color: Ui.line
        }
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast } }
    }
}
