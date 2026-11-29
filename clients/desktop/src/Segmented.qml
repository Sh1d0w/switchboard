import QtQuick

// A row of choices, one picked: a highlight slides to the picked one.
//   Segmented { options: [{ key: "allow", label: qsTr("Allow") }, …]; current: "ask"; onPicked: (k) => … }
Rectangle {
    id: seg
    property var options: []
    property string current: ""
    property bool small: false
    // the picked one's tint, by key (default the accent)
    property var tints: ({})
    signal picked(string key)
    property bool repick: false // picking the current one counts too (to confirm it)
    readonly property int index: Math.max(0, options.findIndex(o => o.key === current))
    readonly property real cellW: options.length ? (width - 4) / options.length : 0
    property real cellMin: small ? 50 : 66 // each choice's width when nothing sets the row's
    implicitWidth: options.length * cellMin + 4
    implicitHeight: small ? 24 : 30
    radius: Math.max(Ui.smallRadius, small ? 6 : 8)
    color: Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.55)
    border.color: Ui.line
    opacity: enabled ? 1 : 0.5

    Rectangle {
        visible: seg.options.findIndex(o => o.key === seg.current) >= 0
        x: 2 + seg.index * seg.cellW
        y: 2
        width: seg.cellW
        height: seg.height - 4
        radius: seg.radius - 2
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
                Text {
                    id: label
                    anchors.centerIn: parent
                    textFormat: Text.PlainText
                    text: modelData.label
                    color: seg.current === modelData.key ? Ui.strong : hover.hovered ? Ui.text : Ui.muted
                    font.pixelSize: seg.small ? Ui.fontSmall : Ui.fontSmall + 1
                    font.weight: seg.current === modelData.key ? Font.DemiBold : Font.Normal
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                }
                HoverHandler { id: hover; cursorShape: seg.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor }
                TapHandler { enabled: seg.enabled; onTapped: if (seg.repick || seg.current !== modelData.key) seg.picked(modelData.key) }
            }
        }
    }
}
