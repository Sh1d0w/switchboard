import QtQuick

// A row of choices, one picked: a highlight slides to the picked one.
//   Segmented { options: [{ key: "allow", label: qsTr("Allow") }, …]; current: "ask"; onPicked: (k) => … }
// (an option's icon, a name from src/icons, leads its label: { key, label, icon }; dot: what it
//  shows has something new)
Rectangle {
    id: seg
    property var options: []
    property string current: ""
    property bool small: false
    // the picked one's tint, by key (default the accent)
    property var tints: ({})
    signal picked(string key)
    property bool repick: false // picking the current one counts too (to confirm it)
    // effort levels as keys: each choice shows its EffortMeter ("" shows meterDefault's, dimmed)
    property bool meters: false
    property string meterDefault: ""
    readonly property int index: Math.max(0, options.findIndex(o => o.key === current))
    readonly property real cellW: options.length ? (width - 4) / options.length : 0
    property real cellMin: small ? 50 : 66 // each choice's width when nothing sets the row's
    implicitWidth: options.length * cellMin + 4
    implicitHeight: (small ? 24 : 30) + (meters ? 16 : 0) // (meters: above each label)
    radius: height / 2
    color: Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.55)
    border.color: Ui.line
    opacity: enabled ? 1 : 0.5
    // one Tab stop: Left and Right pick the choice beside it
    function step(d) {
        const at = options.findIndex(o => o.key === current), to = Math.max(0, Math.min(options.length - 1, at + d))
        if (to !== at && options.length) picked(options[to].key)
    }
    activeFocusOnTab: Ui.tabStops || activeFocus
    Keys.onLeftPressed: step(-1)
    Keys.onRightPressed: step(1)
    Keys.onSpacePressed: (e) => { if (repick && !e.isAutoRepeat) picked(current); else e.accepted = false }
    FocusRing { corner: seg.radius }

    Rectangle {
        visible: seg.options.findIndex(o => o.key === seg.current) >= 0
        x: 2 + seg.index * seg.cellW
        y: 2
        width: seg.cellW
        height: seg.height - 4
        radius: height / 2
        readonly property color tint: seg.tints[seg.current] || Ui.accent
        color: Qt.rgba(tint.r, tint.g, tint.b, 0.22)
        border.color: Qt.rgba(tint.r, tint.g, tint.b, 0.6)
        Behavior on x { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        Behavior on color { ColorAnimation { duration: Ui.normal } }
    }
    Row {
        id: row
        x: 2; y: 2
        Repeater {
            model: seg.options
            delegate: Item {
                required property var modelData
                width: seg.cellW
                height: seg.height - 4
                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData.label + (modelData.dot ? ", " + qsTr("new") : "")
                Accessible.checkable: true
                Accessible.checked: seg.current === modelData.key
                Accessible.onPressAction: if (seg.enabled && (seg.repick || seg.current !== modelData.key)) seg.picked(modelData.key)
                Column {
                    anchors.centerIn: parent
                    spacing: 3
                EffortMeter {
                    visible: seg.meters
                    anchors.horizontalCenter: parent.horizontalCenter
                    level: modelData.key || seg.meterDefault
                    tint: modelData.key && seg.current === modelData.key ? Ui.accentInk : Ui.muted
                }
                Row { // (an icon before the label when the option has one)
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 5
                    Icon {
                        visible: !!modelData.icon
                        anchors.verticalCenter: parent.verticalCenter
                        name: modelData.icon || ""
                        size: 13
                        color: label.color
                    }
                    Text {
                        id: label
                        textFormat: Text.PlainText
                        text: modelData.label
                        color: seg.current === modelData.key ? Ui.strong : hover.hovered ? Ui.text : Ui.muted
                        font.pixelSize: seg.small ? Ui.fontSmall : Ui.fontBody
                        font.weight: seg.current === modelData.key ? Font.DemiBold : Font.Normal
                        Behavior on color { ColorAnimation { duration: Ui.fast } }
                    }
                    Rectangle { objectName: "segmentDot"; visible: !!modelData.dot; anchors.verticalCenter: parent.verticalCenter; width: 6; height: 6; radius: height / 2; color: Ui.accent }
                }
                }
                HoverHandler { id: hover; cursorShape: seg.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor }
                TapHandler { enabled: seg.enabled; onTapped: if (seg.repick || seg.current !== modelData.key) seg.picked(modelData.key) }
            }
        }
    }
}
