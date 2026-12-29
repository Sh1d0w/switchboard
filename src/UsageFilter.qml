import QtQuick
import QtQuick.Controls.Basic as B

// One of the Usage page's filters: a field that lists its options to tick, and names what is
// ticked ("2 accounts" for several). Its cross clears it.
//   UsageFilter { icon: "bot"; all: qsTr("All models"); options: [{ id, name, note }]; picked: [ids]; onFlipped: (id) => … }
B.AbstractButton {
    id: f
    property string glyph: ""
    property string all: ""
    property string several: "" // "%1 accounts"
    property var options: []
    property var picked: []
    readonly property bool on: picked.length > 0
    signal flipped(string id)
    signal cleared()
    implicitWidth: 172
    implicitHeight: 34
    leftPadding: 10
    rightPadding: 30
    hoverEnabled: true
    activeFocusOnTab: true
    text: picked.length === 0 ? all : picked.length === 1 ? (options.find(o => o.id === picked[0]) || { name: picked[0] }).name : several.arg(picked.length)
    Accessible.role: Accessible.ComboBox
    Accessible.name: text
    onClicked: pop.visible ? pop.close() : pop.open()
    Keys.onReturnPressed: pop.open()
    Keys.onDownPressed: pop.open()
    contentItem: Row {
        spacing: 8
        Icon { anchors.verticalCenter: parent.verticalCenter; name: f.glyph; size: 14; color: f.on ? Ui.strong : Ui.text }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 22
            textFormat: Text.PlainText
            text: f.text
            elide: Text.ElideRight
            color: Ui.strong
            font.pixelSize: Ui.fontBody
        }
    }
    background: Rectangle {
        radius: Ui.rowCorner
        color: f.on ? Ui.fillHot : f.hovered && !pop.visible ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.55)
        border.color: pop.visible || f.visualFocus ? Ui.accent : Ui.line
        HoverHandler { cursorShape: Qt.PointingHandCursor }
    }
    Icon {
        visible: !f.on
        anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
        name: "chevron-down"; size: 14; color: f.hovered || pop.visible ? Ui.strong : Ui.text
        rotation: pop.visible ? 180 : 0
        Behavior on rotation { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
    }
    B.AbstractButton {
        objectName: "usageFilterClear"
        visible: f.on
        anchors { right: parent.right; rightMargin: 3; verticalCenter: parent.verticalCenter }
        width: 28; height: 28
        activeFocusOnTab: true
        Accessible.name: qsTr("Clear: %1").arg(f.text)
        onClicked: f.cleared()
        contentItem: Item { Icon { anchors.centerIn: parent; name: "x"; size: 14; color: parent.parent.hovered ? Ui.strong : Ui.text } }
        background: Rectangle { radius: Ui.rowCorner; color: "transparent"; border.width: 2; border.color: parent.visualFocus ? Ui.accent : "transparent" }
        HoverHandler { cursorShape: Qt.PointingHandCursor }
    }
    B.Popup {
        id: pop
        y: f.height + 4
        x: f.width - width
        width: Math.max(f.width, 240)
        margins: 8
        padding: 5
        focus: true
        closePolicy: B.Popup.CloseOnEscape | B.Popup.CloseOnPressOutsideParent
        onOpened: list.forceActiveFocus()
        onClosed: f.forceActiveFocus()
        background: Glass {}
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast } }
        contentItem: ListView {
            id: list
            implicitHeight: Math.min(contentHeight, 300)
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            keyNavigationEnabled: true
            currentIndex: 0
            // (ids, not the rows: ticking one keeps the list where it is)
            model: [""].concat(f.options.map(o => o.id))
            B.ScrollIndicator.vertical: B.ScrollIndicator {}
            Keys.onReturnPressed: pick(model[currentIndex])
            Keys.onSpacePressed: pick(model[currentIndex])
            function pick(id) { if (id === "") { f.cleared(); pop.close() } else f.flipped(id) }
            // the pointer picks a row when it moves, not when rows move under it
            property var seen: null
            function hover(at, p) {
                if (seen && seen.x === p.x && seen.y === p.y) return
                seen = Qt.point(p.x, p.y)
                currentIndex = at
            }
            delegate: PickedRow {
                id: opt
                required property int index
                required property string modelData
                readonly property var option: f.options.find(o => o.id === modelData) || { name: f.all }
                readonly property bool ticked: modelData === "" ? !f.on : f.picked.includes(modelData)
                objectName: "usageOption"
                width: ListView.view.width
                height: 32
                lit: ListView.isCurrentItem && list.activeFocus
                Accessible.role: Accessible.CheckBox
                Accessible.name: option.name
                Accessible.checkable: true
                Accessible.checked: ticked
                Accessible.onPressAction: list.pick(modelData)
                Icon { x: 8; anchors.verticalCenter: parent.verticalCenter; visible: opt.ticked; name: "check"; size: 14; color: Ui.accentInk }
                Text {
                    x: 30
                    width: parent.width - x - note.implicitWidth - 18
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: opt.option.name
                    elide: Text.ElideRight
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody
                }
                Text {
                    id: note
                    anchors { right: parent.right; rightMargin: 9; verticalCenter: parent.verticalCenter }
                    textFormat: Text.PlainText
                    text: opt.option.note || ""
                    color: Ui.mutedOn(opt.lit)
                    font.pixelSize: Ui.fontSmall
                }
                HoverHandler { cursorShape: Qt.PointingHandCursor; onPointChanged: if (hovered) list.hover(opt.index, point.scenePosition) }
                TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: { list.currentIndex = opt.index; list.pick(opt.modelData) } }
            }
        }
    }
}
