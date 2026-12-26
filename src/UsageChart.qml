import QtQuick

// Usage over time as bars, one per bucket, each stacked by account (usage.js: view's series).
// ghost: the total stands faintly behind what a filter shows. A bar's figure stands on it
// where there is room; pointing at a bar always names it.
Item {
    id: chart
    property var series: []
    property real peak: 0
    property bool ghost: false
    property var labelOf: (b) => b.local    // under a bar
    property var titleOf: labelOf           // in the tip
    property var valueOf: (v) => String(v)
    property var colorOf: (account) => Ui.accent
    property var nameOf: (account) => account
    readonly property real slot: series.length ? width / series.length : width
    readonly property real barWidth: Math.min(56, Math.max(2, Math.floor(slot * 0.62)))
    readonly property real base: height - 24
    readonly property real headroom: 22
    readonly property bool figures: slot >= 52
    readonly property int every: Math.max(1, Math.ceil(46 / slot)) // (labels that would touch are skipped, the last one stays)
    property int hovered: -1
    implicitHeight: 196
    function h(v) { return peak > 0 ? v / peak * (base - headroom) : 0 }

    Rectangle { x: 0; y: chart.base; width: chart.width; height: 1; color: Ui.line }
    Repeater {
        model: chart.series
        Item {
            id: bar
            required property int index
            required property var modelData
            objectName: "usageBar"
            x: index * chart.slot
            width: chart.slot
            height: chart.height
            Accessible.role: Accessible.StaticText
            Accessible.name: chart.titleOf(modelData) + ": " + chart.valueOf(modelData.value)
            Rectangle { // the one pointed at
                visible: chart.hovered === bar.index
                y: chart.headroom - 20; width: parent.width; height: chart.base - y
                color: Ui.selection; opacity: 0.45; radius: Ui.rowCorner
            }
            Rectangle {
                visible: chart.ghost && bar.modelData.all > 0
                anchors.horizontalCenter: parent.horizontalCenter
                width: chart.barWidth; height: Math.max(1, chart.h(bar.modelData.all)); y: chart.base - height
                radius: Math.min(Ui.thumbCorner, width / 3)
                color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.22)
            }
            Column {
                id: stack
                anchors.horizontalCenter: parent.horizontalCenter
                y: chart.base - height
                spacing: 0
                Repeater {
                    // (the first account stands at the bottom; a hairline of the card between two)
                    model: bar.modelData.parts.slice().reverse()
                    Item {
                        required property int index
                        required property var modelData
                        readonly property real full: Math.max(1, chart.h(modelData.value))
                        readonly property int gap: index > 0 && full > 4 ? 2 : 0
                        width: chart.barWidth; height: full
                        Rectangle {
                            y: parent.gap; width: parent.width; height: parent.height - parent.gap
                            topLeftRadius: parent.index === 0 ? Math.min(4, width / 3, height) : 1; topRightRadius: topLeftRadius
                            color: chart.colorOf(parent.modelData.account)
                        }
                    }
                }
            }
            Text {
                visible: chart.figures && bar.modelData.value > 0
                anchors.horizontalCenter: parent.horizontalCenter
                y: chart.base - stack.height - height - 3
                textFormat: Text.PlainText
                text: chart.valueOf(bar.modelData.value)
                color: bar.modelData.now ? Ui.strong : Ui.text
                font.pixelSize: Ui.fontSmall
                font.weight: bar.modelData.now ? Font.DemiBold : Font.Normal
            }
            Text {
                readonly property int fromEnd: chart.series.length - 1 - bar.index
                visible: chart.series.length > 24 ? fromEnd % chart.every === 0 : bar.index % chart.every === 0
                anchors.horizontalCenter: parent.horizontalCenter
                y: chart.base + 7
                textFormat: Text.PlainText
                text: chart.labelOf(bar.modelData)
                color: bar.modelData.now ? Ui.strong : Ui.text
                opacity: bar.modelData.now ? 1 : bar.modelData.future ? 0.45 : 0.8
                font.pixelSize: Ui.fontSmall
                font.weight: bar.modelData.now ? Font.DemiBold : Font.Normal
            }
            HoverHandler { onHoveredChanged: if (hovered) chart.hovered = bar.index; else if (chart.hovered === bar.index) chart.hovered = -1 }
        }
    }
    Rectangle { // the bar pointed at, account by account
        id: tip
        readonly property var bucket: chart.series[chart.hovered] || null
        readonly property real middle: (chart.hovered + 0.5) * chart.slot
        objectName: "usageTip"
        visible: bucket !== null && !bucket.future
        z: 2
        width: Math.max(150, lines.implicitWidth + 24)
        height: lines.implicitHeight + 20
        x: middle + chart.barWidth / 2 + 8 + width <= chart.width ? middle + chart.barWidth / 2 + 8 : Math.max(0, middle - chart.barWidth / 2 - 8 - width)
        y: 4
        radius: Ui.rowCorner
        color: Ui.raised
        border.color: Ui.line
        Column {
            id: lines
            x: 12; y: 10
            spacing: 5
            Text { textFormat: Text.PlainText; text: tip.bucket ? chart.titleOf(tip.bucket) + "   " + chart.valueOf(tip.bucket.value) : ""; color: Ui.strong; font.pixelSize: Ui.fontSmall; font.weight: Font.DemiBold }
            Repeater {
                model: tip.bucket ? tip.bucket.parts : []
                Row {
                    required property var modelData
                    spacing: 6
                    Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: height / 2; color: chart.colorOf(modelData.account) }
                    Text { textFormat: Text.PlainText; text: chart.nameOf(modelData.account) + "   " + chart.valueOf(modelData.value); color: Ui.text; font.pixelSize: Ui.fontSmall }
                }
            }
            Text {
                visible: chart.ghost && tip.bucket !== null
                textFormat: Text.PlainText
                text: tip.bucket ? qsTr("Everything: %1").arg(chart.valueOf(tip.bucket.all)) : ""
                color: Ui.text; opacity: 0.8
                font.pixelSize: Ui.fontSmall
            }
        }
    }
}
