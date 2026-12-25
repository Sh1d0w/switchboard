import QtQuick
import QtQuick.Layouts

// A request on a Work card: "storefront #215 running Draft", or (wide) a row with its title
// and, when nothing stands in its way, Review and merge. It only ever opens the request.
Rectangle {
    id: wp
    objectName: "workPull"
    required property var pr
    property bool wide: false
    property real maxWidth: 400
    readonly property var look: Ui.prLook(pr.state, pr.draft)
    readonly property var glyph: pr.state === "open" ? Ui.prGlyph(pr) : null
    signal tapped()
    implicitWidth: Math.min(line.implicitWidth, maxWidth)
    implicitHeight: wide ? 42 : 20
    radius: Math.max(Ui.smallRadius, 4)
    color: !wide ? "transparent" : hover.hovered ? Ui.selection : Ui.sidebar
    border.color: wide ? Ui.line : "transparent"
    border.width: wide ? 1 : 0
    Accessible.role: Accessible.Button
    Accessible.name: (pr.title || "") + ", " + pr.repo + " #" + pr.number + (glyph ? ", " + glyph.word : "")
    Accessible.onPressAction: tapped()
    RowLayout {
        id: line
        anchors.fill: parent
        anchors.leftMargin: wp.wide ? 12 : 0; anchors.rightMargin: wp.wide ? 8 : 0
        spacing: wp.wide ? 10 : 6
        Icon { name: wp.look.icon; size: wp.wide ? 15 : 14; color: Ui.ink(wp.look.tint) }
        Text {
            visible: wp.wide
            Layout.fillWidth: true
            textFormat: Text.PlainText
            text: wp.pr.title || qsTr("Untitled request")
            color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.Medium
            elide: Text.ElideRight
        }
        Text {
            Layout.fillWidth: !wp.wide
            Layout.maximumWidth: Math.ceil(implicitWidth)
            textFormat: Text.PlainText
            text: wp.pr.repo + " #" + wp.pr.number
            color: hover.hovered ? Ui.strong : Ui.muted
            font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono
            elide: Text.ElideRight
        }
        Icon { visible: !!wp.glyph; name: wp.glyph ? wp.glyph.icon : ""; size: 12; color: wp.glyph ? Ui.ink(wp.glyph.tint) : Ui.muted }
        Text {
            visible: !!wp.glyph
            Layout.leftMargin: wp.wide ? -5 : -2
            textFormat: Text.PlainText
            text: wp.glyph ? wp.glyph.word : ""
            color: wp.glyph ? Ui.ink(wp.glyph.tint) : Ui.muted
            font.pixelSize: Ui.fontSmall + 1
        }
        Tag { visible: wp.pr.draft || wp.pr.state !== "open"; text: wp.look.text; tone: wp.pr.state === "open" ? Ui.muted : wp.look.tint }
        Rectangle {
            objectName: "workReview"
            visible: wp.wide && wp.pr.ready === true
            implicitWidth: word.implicitWidth + 20
            implicitHeight: 26
            radius: Ui.smallRadius
            color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, hover.hovered ? 0.26 : 0.14)
            border.color: Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.45)
            Text {
                id: word
                anchors.centerIn: parent
                textFormat: Text.PlainText
                text: qsTr("Review and merge")
                color: Ui.accentInk; font.pixelSize: Ui.fontSmall; font.weight: Font.DemiBold
            }
        }
    }
    KeyPress { inset: wp.wide; corner: wp.radius; onPressed: wp.tapped() }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: wp.tapped() }
}
