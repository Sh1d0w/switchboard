import QtQuick
import QtQuick.Controls

// One code block of an answer: a quiet surface a shade darker than the chat, a header with
// the language and a copy button, and highlighted monospace code that scrolls sideways (or
// wraps, from the header). Long blocks fold to their first lines with "Show all"; while an
// answer streams, an open block shows its newest lines and keeps its height.
//   CodeBlock { code: "go build ./..."; lang: "bash" }
Rectangle {
    id: block
    property string code: ""
    property string lang: ""
    property bool closed: true
    property bool live: false // the answer is still streaming
    property int lines: 1
    property bool wrap: false
    property bool expanded: false

    readonly property int fold: 20 // lines shown folded, and while an open block grows
    readonly property bool long: lines > fold
    readonly property bool growing: live && !closed
    readonly property bool folded: long && !expanded && !growing
    // where the streaming caret goes: after the last character, in block coordinates
    readonly property rect caret: {
        const r = edit.positionToRectangle(edit.length)
        return Qt.rect(view.x + edit.x - view.contentX + r.x, view.y + edit.y - view.contentY + r.y, r.width, r.height)
    }
    readonly property string label: ({ cpp: "c++", javascript: "javascript", "": qsTr("text") })[lang] ?? lang

    implicitHeight: header.height + view.height + (footer.visible ? footer.height : 0)
    radius: 8
    color: Ui.sidebar
    border.color: Qt.rgba(Ui.lineBase.r, Ui.lineBase.g, Ui.lineBase.b, 0.4)

    FontMetrics { id: metrics; font.family: Ui.mono; font.pixelSize: Ui.fontBody }

    Item {
        id: header
        width: parent.width
        height: 34
        Text {
            anchors.left: parent.left
            anchors.leftMargin: 14
            anchors.right: actions.left
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText // the language comes from the agent
            text: block.label
            color: Ui.muted
            font.pixelSize: Ui.fontBody + 1
            font.capitalization: Font.SmallCaps
            font.letterSpacing: 0.8
            font.weight: Font.Medium
            elide: Text.ElideRight
        }
        Row {
            id: actions
            anchors.right: parent.right
            anchors.rightMargin: 5
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            IconButton {
                anchors.verticalCenter: parent.verticalCenter
                visible: block.wrap || edit.implicitWidth > view.width + 1
                implicitWidth: 26
                implicitHeight: 26
                icon: "text-wrap"
                iconSize: 14
                tint: Ui.muted
                active: block.wrap
                tip: block.wrap ? qsTr("Don't wrap lines") : qsTr("Wrap long lines")
                onClicked: block.wrap = !block.wrap
            }
            CopyButton {
                anchors.verticalCenter: parent.verticalCenter
                text: block.code
                labelled: true
            }
        }
        Rectangle {
            anchors.bottom: parent.bottom
            x: 1
            width: parent.width - 2
            height: 1
            color: Qt.rgba(Ui.lineBase.r, Ui.lineBase.g, Ui.lineBase.b, 0.28)
        }
    }

    Flickable {
        id: view
        x: 1
        y: header.height
        width: parent.width - 2
        height: edit.height
        contentWidth: edit.width
        contentHeight: edit.height
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        acceptedButtons: Qt.NoButton // a drag selects text; the wheel and touchpads scroll
        clip: true
        // a slim thumb, faint while idle so a wide block shows it scrolls
        ScrollBar.horizontal: ScrollBar {
            id: hbar
            policy: ScrollBar.AsNeeded
            height: 10
            padding: 3
            background: Item {}
            contentItem: Rectangle {
                implicitHeight: 4
                radius: 2
                color: Ui.muted
                opacity: hbar.size >= 1 ? 0 : hbar.pressed ? 0.9 : hbar.active || hbar.hovered ? 0.65 : 0.3
                Behavior on opacity { NumberAnimation { duration: Ui.normal } }
            }
        }

        TextEdit {
            id: edit
            // as wide as the widest line, so diff line colours reach the edge when scrolled
            width: block.wrap ? view.width : Math.max(view.width, implicitWidth)
            topPadding: 10
            bottomPadding: 12
            leftPadding: 14
            rightPadding: 14
            textFormat: TextEdit.RichText // escaped spans from the highlighter; no links, no images
            // re-highlighted when the theme changes; a folded block lays out only what shows
            text: (markdown.revision, markdown.highlight(block.code, block.lang,
                                                    block.folded ? block.fold : block.growing ? -block.fold : 0))
            color: Ui.text
            font.family: Ui.mono
            font.pixelSize: Ui.fontBody
            wrapMode: block.wrap ? TextEdit.WrapAnywhere : TextEdit.NoWrap
            tabStopDistance: metrics.averageCharacterWidth * 4
            readOnly: true
            selectByMouse: true
            selectionColor: Ui.selection
            selectedTextColor: Ui.strong
        }
    }

    // the folded part fades out under "Show all"
    Rectangle {
        visible: block.folded
        x: view.x
        width: view.width
        height: 44
        anchors.bottom: view.bottom
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.rgba(block.color.r, block.color.g, block.color.b, 0) }
            GradientStop { position: 1; color: block.color }
        }
    }

    Item {
        id: footer
        visible: block.long
        y: view.y + view.height
        width: parent.width
        height: 32
        Rectangle {
            x: 1
            width: parent.width - 2
            height: 1
            color: Qt.rgba(Ui.lineBase.r, Ui.lineBase.g, Ui.lineBase.b, block.folded ? 0 : 0.28)
        }
        Row {
            anchors.centerIn: parent
            spacing: 6
            Icon {
                anchors.verticalCenter: parent.verticalCenter
                visible: !block.growing
                name: block.expanded ? "chevron-up" : "chevron-down"
                size: 14
                color: moreHover.hovered ? Ui.strong : Ui.muted
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: block.growing ? qsTr("%1 lines").arg(block.lines)
                    : block.expanded ? qsTr("Show less") : qsTr("Show all %1 lines").arg(block.lines)
                color: moreHover.hovered ? Ui.strong : Ui.muted
                font.pixelSize: Ui.fontSmall
                font.features: { "tnum": 1 }
                Behavior on color { ColorAnimation { duration: Ui.fast } }
            }
        }
        HoverHandler { id: moreHover; enabled: !block.growing; cursorShape: Qt.PointingHandCursor }
        TapHandler { enabled: !block.growing; onTapped: block.expanded = !block.expanded }
    }
}
