import QtQuick
import QtQuick.Templates as T

// The one tooltip on screen (tip.cpp shows it for every Tip): above its item, or below it when
// there's no room, or to its right (beside). As a help note (InfoTip.qml): wider, below its icon, with a link.
T.ToolTip {
    id: tip
    objectName: "tip"
    property string keys: ""
    property string link: ""
    property bool note: false
    property bool beside: false
    readonly property int textMax: (note ? 300 : 280) - 2 * horizontalPadding

    x: !parent ? 0 : beside ? parent.width + 6 : Math.round((parent.width - width) / 2)
    y: beside && parent ? Math.round((parent.height - height) / 2) : note && parent ? parent.height + 6 : -height - 6
    // (the cap is in the implicit size: a width set here would be lost with the next text)
    implicitWidth: contentItem.implicitWidth + 2 * horizontalPadding
    implicitHeight: contentItem.implicitHeight + 2 * verticalPadding
    margins: 8
    horizontalPadding: note ? 12 : 8
    verticalPadding: note ? 10 : 5
    enabled: note // (a tooltip lets clicks through to what it covers)
    closePolicy: T.Popup.NoAutoClose

    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast } }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Ui.fast } }

    contentItem: Item {
        implicitWidth: !line.visible ? caps.width : line.width + (caps.visible ? caps.width + 6 : 0)
        implicitHeight: Math.max(16, line.visible ? line.height : 0) + (more.visible ? more.height + 6 : 0)
        Text {
            id: line
            objectName: "tipText"
            readonly property real room: tip.textMax - (caps.visible ? caps.width + 6 : 0)
            visible: text !== ""
            // as narrow as its longest line
            width: tip.note ? room : Math.min(implicitWidth, room, wrapped.contentWidth + 1)
            text: tip.text
            textFormat: Text.PlainText // (titles, names and errors: never markup)
            font.pixelSize: tip.note ? Ui.fontBody : Ui.fontSmall
            lineHeight: tip.note ? 18 : 16
            lineHeightMode: Text.FixedHeight
            wrapMode: Text.Wrap
            maximumLineCount: tip.note ? 12 : 3 + tip.text.split("\n").length // (a long first line never costs the last ones)
            elide: Text.ElideRight
            color: Ui.tipInk
        }
        Text { // (measures the wrapped lines)
            id: wrapped
            visible: false
            width: line.room
            text: line.text
            textFormat: Text.PlainText
            font: line.font
            wrapMode: Text.Wrap
        }
        Row {
            id: caps
            anchors.right: parent.right
            visible: tip.keys !== ""
            spacing: 2
            Repeater {
                model: tip.keys === "" ? [] : tip.keys.split(/\+(?=.)/) // ("Ctrl++" ends in a plus)
                Rectangle {
                    required property string modelData
                    width: Math.max(16, cap.implicitWidth + 8)
                    height: 16
                    radius: Ui.thumbCorner
                    color: Qt.rgba(Ui.tipInk.r, Ui.tipInk.g, Ui.tipInk.b, 0.1)
                    border.color: Ui.line
                    Text { id: cap; objectName: "tipKey"; anchors.centerIn: parent; text: parent.modelData; textFormat: Text.PlainText; font.pixelSize: Ui.fontSmall; color: Ui.tipInk }
                }
            }
        }
        Text {
            id: more
            objectName: "tipLink"
            visible: tip.link !== ""
            y: line.height + 6
            text: qsTr("Learn more")
            textFormat: Text.PlainText
            font.pixelSize: Ui.fontBody
            font.underline: moreArea.containsMouse
            color: Ui.link
            // (a TapHandler gets no tap in a tooltip's popup)
            MouseArea { id: moreArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: backend.openLink(tip.link) }
        }
    }

    background: Item {
        SoftShadow {
            anchors.fill: parent
            radius: box.radius
            offsetY: 4
            blur: 14
            color: Qt.rgba(0, 0, 0, Ui.light ? 0.16 : 0.4)
        }
        Rectangle {
            id: box
            objectName: "tipBox"
            anchors.fill: parent
            radius: Ui.rowCorner
            color: Ui.tipGround
            border.color: Ui.line
        }
    }
}
