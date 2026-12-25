import QtQuick
import QtQuick.Layouts

// A labelled meter, e.g. "Memory ··· 41%" over a bar and "27.5 GB of 62.7 GB". The fill and
// the number ease to each new reading; the bar turns to warn above 80% and bad above 90%,
// with a word that says so (never colour alone). Not known yet: a shimmer and a dash.
ColumnLayout {
    id: meter
    property string label: ""
    property string sublabel: ""   // quiet, beside the label (a mount point)
    property string detail: ""     // under the bar
    property real value: 0         // 0..1
    property bool known: true
    property bool large: false     // the headline meters (CPU, memory)
    property string highText: qsTr("high")
    property string fullText: qsTr("very high")
    readonly property real level: known ? Math.max(0, Math.min(1, value)) : 0
    readonly property color tint: level >= 0.9 ? Ui.bad : level >= 0.8 ? Ui.warn : Ui.accent
    property real shown: level
    Behavior on shown { NumberAnimation { duration: Ui.slow * 2; easing.type: Easing.OutCubic } }
    spacing: 6

    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Text {
            textFormat: Text.PlainText
            text: meter.label
            color: Ui.strong
            font.pixelSize: meter.large ? Ui.fontBody + 1 : Ui.fontBody
            font.weight: Font.DemiBold
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            visible: text !== ""
            text: meter.sublabel
            color: Ui.secondary
            font.pixelSize: Ui.fontSmall
            font.family: Ui.mono
            elide: Text.ElideMiddle
        }
        Item { Layout.fillWidth: meter.sublabel === "" }
        Chip {
            id: flag
            text: meter.level >= 0.9 ? meter.fullText : meter.highText
            tint: meter.tint
            filled: true
            opacity: meter.level >= 0.8 ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Ui.normal } }
        }
        Text {
            textFormat: Text.PlainText
            text: meter.known ? Math.round(meter.shown * 100) + "%" : "—"
            color: Ui.strong
            font.pixelSize: meter.large ? Ui.fontTitle : Ui.fontBody
            font.family: Ui.mono // digits keep their width as they change
            font.weight: meter.large ? Font.DemiBold : Font.Medium
        }
    }

    Rectangle { // the track
        id: track
        Layout.fillWidth: true
        implicitHeight: meter.large ? 8 : 6
        radius: height / 2
        color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.2)
        clip: true
        Rectangle {
            width: meter.shown > 0.002 ? Math.max(parent.height, parent.width * meter.shown) : 0
            height: parent.height
            radius: height / 2
            color: meter.tint
            Behavior on color { ColorAnimation { duration: Ui.slow } }
        }
        Rectangle { // waiting for the first reading
            visible: !meter.known
            width: parent.width * 0.3
            height: parent.height
            radius: height / 2
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: "transparent" }
                GradientStop { position: 0.5; color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.35) }
                GradientStop { position: 1; color: "transparent" }
            }
            NumberAnimation on x {
                running: !meter.known && meter.visible
                loops: Animation.Infinite
                from: -track.width * 0.3; to: track.width
                duration: 1200
                easing.type: Easing.InOutQuad
            }
        }
    }

    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        visible: text !== ""
        text: meter.known ? meter.detail : " "
        color: Ui.secondary
        font.pixelSize: Ui.fontSmall
        elide: Text.ElideRight
    }
}
