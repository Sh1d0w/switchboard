import QtQuick

// A share of the longest, stacked by account: parts are [{ account, value }].
Rectangle {
    id: bar
    property var parts: []
    property real of: 0
    property var colorOf: (account) => Ui.accent
    implicitHeight: 6
    radius: height / 2
    color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.22)
    Row {
        Repeater {
            model: bar.parts
            Rectangle {
                required property int index
                required property var modelData
                readonly property bool last: index === bar.parts.length - 1
                width: bar.of > 0 ? Math.max(2, bar.width * modelData.value / bar.of) : 0
                height: bar.height
                topLeftRadius: index === 0 ? height / 2 : 0; bottomLeftRadius: topLeftRadius
                topRightRadius: last ? height / 2 : 0; bottomRightRadius: topRightRadius
                color: bar.colorOf(modelData.account)
            }
        }
    }
}
