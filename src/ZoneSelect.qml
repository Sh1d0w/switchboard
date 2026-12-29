import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A time zone: the IANA id, chosen from a list that filters as you type (Up/Down, Enter).
// "" is the server's own time (automations from before zones), offered only for those.
Rectangle {
    id: zs
    property string zone: ""
    property string serverZone: ""
    property bool offerServer: false
    signal picked(string zone)
    readonly property string label: zone !== "" ? zone.replace(/_/g, " ") : qsTr("Server time (%1)").arg(serverZone || qsTr("unknown"))
    implicitHeight: 34
    implicitWidth: 240
    radius: Ui.rowCorner
    color: zHover.hovered && !pop.visible ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.55)
    border.color: pop.visible || zs.activeFocus ? Ui.accent : Ui.line
    activeFocusOnTab: true
    Keys.onSpacePressed: pop.open()
    Keys.onReturnPressed: pop.open()
    Behavior on color { ColorAnimation { duration: Ui.fast } }
    Text {
        x: 11
        width: parent.width - 40
        anchors.verticalCenter: parent.verticalCenter
        textFormat: Text.PlainText
        text: zs.label
        color: Ui.strong
        font.pixelSize: Ui.fontBody
        elide: Text.ElideRight
    }
    Icon {
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        name: "chevron-down"
        size: 16
        color: zHover.hovered || pop.visible ? Ui.strong : Ui.muted
        rotation: pop.visible ? 180 : 0
        Behavior on rotation { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
    }
    HoverHandler { id: zHover; cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: pop.visible ? pop.close() : pop.open() }

    Popup {
        id: pop
        // under the field, else on the larger side: never over it, where the pointer that opened it is
        property bool above: false
        property real room: 320
        onAboutToShow: {
            const top = zs.mapToItem(null, 0, 0).y, under = zs.Window.height - top - zs.height - 12
            above = under < 320 && top - 12 > under
            room = above ? top - 12 : under
        }
        y: above ? -height - 4 : zs.height + 4
        width: Math.max(zs.width, 300)
        height: Math.min(320, room)
        padding: 6
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        onOpened: { filter.text = ""; filter.forceActiveFocus(); list.currentIndex = Math.max(0, list.model.indexOf(zs.zone)) ; list.positionViewAtIndex(list.currentIndex, ListView.Center) }
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast } }
        background: Glass {}
        contentItem: ColumnLayout {
            spacing: 6
            Field {
                id: filter
                Layout.fillWidth: true
                placeholderText: qsTr("Search time zones, e.g. Sofia or New York")
                leftPadding: 30
                Icon { x: 10; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 14; color: Ui.muted }
                Keys.onDownPressed: list.currentIndex = Math.min(list.count - 1, list.currentIndex + 1)
                Keys.onUpPressed: list.currentIndex = Math.max(0, list.currentIndex - 1)
                Keys.onReturnPressed: list.choose(list.currentIndex)
                Keys.onEnterPressed: list.choose(list.currentIndex)
                onTextChanged: list.currentIndex = 0
            }
            ListView {
                id: list
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                highlightMoveDuration: Ui.fast
                ScrollBar.vertical: ScrollBar {}
                // the server's own time first (where it's on offer), then the zones that match
                model: (zs.offerServer || zs.zone === "" ? [""] : []).concat(Array.from(schedule.findZones(filter.text, 400)))
                function choose(i) {
                    if (i < 0 || i >= count) return
                    zs.picked(model[i])
                    pop.close()
                    zs.forceActiveFocus()
                }
                // the pointer picks a row when it moves, not when rows move under it
                property var seen: null
                function hover(at, p) {
                    if (seen && seen.x === p.x && seen.y === p.y) return
                    seen = Qt.point(p.x, p.y)
                    currentIndex = at
                }
                highlight: PickedRow {}
                delegate: Item {
                    required property string modelData
                    required property int index
                    width: list.width
                    height: 28
                    Text {
                        x: 10
                        width: parent.width - 20
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: modelData === "" ? qsTr("Server time (%1)").arg(zs.serverZone || qsTr("unknown")) : modelData.replace(/_/g, " ")
                        color: modelData === zs.zone ? Ui.accentInk : Ui.strong
                        font.pixelSize: Ui.fontBody
                        elide: Text.ElideRight
                    }
                    HoverHandler { cursorShape: Qt.PointingHandCursor; onPointChanged: if (hovered) list.hover(index, point.scenePosition) }
                    TapHandler { onTapped: list.choose(index) }
                }
            }
        }
    }
}
