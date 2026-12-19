import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// One of the chat's view pills (ChatDock.qml, in the header): a view with its live state on it.
// What it shows is a list of parts, in order:
//   { icon: "git-compare" }                       an icon, 14 px, in the chip's ink
//   { icon: "circle-x", size: 13, tint: Ui.bad }  a status glyph, in its own tint
//   { text: "3 files" }                           a word (kind "label", the default)
//   { text: "#42", kind: "num" }                  a number, DemiBold
//   { text: "+42", kind: "plus" } / "minus"       lines added / removed, mono, in ok / bad
//   { text: "2", kind: "num", tint: Ui.warn }     a number in a status tint
// Status tints stay in every state (on a light theme a shade darker, Ui.ink).
//   DockChip { parts: [{ icon: "layers" }, { text: "Artifacts" }]; tip: "…"; onClicked: … }
Rectangle {
    id: chip
    property var parts: []
    property bool active: false // its tab is showing
    property bool dim: false    // nothing there (still clickable)
    property string tip: ""
    property bool flat: false   // no fill or border at rest (in the header's row)
    property bool animate: true // (colours; off while a chat is switched)
    signal clicked()
    readonly property bool hovered: hover.hovered

    // the parts' width as laid out here, from the fonts (the dock measures every form with it)
    function measure(ps) {
        let w = 20
        for (let i = 0; i < ps.length; ++i) {
            const p = ps[i]
            if (i > 0) w += 6
            if (p.icon) w += p.size || 14
            else w += Math.ceil((p.kind === "plus" || p.kind === "minus" ? fmMono : p.kind === "num" ? fmNum : fmLabel).advanceWidth(p.text))
        }
        return w
    }
    FontMetrics { id: fmLabel; font.pixelSize: Ui.fontSmall + 1 }
    FontMetrics { id: fmNum; font.pixelSize: Ui.fontSmall + 1; font.weight: Font.DemiBold }
    FontMetrics { id: fmMono; font.family: Ui.mono; font.pixelSize: Ui.fontSmall }

    // ink by state: rest, hover, active (its tab shows), dimmed
    readonly property color ink: active ? Ui.accentInk : hovered ? Ui.strong : dim ? Ui.muted : Ui.text
    readonly property color numInk: active ? Ui.accentInk : dim && !hovered ? Ui.muted : Ui.strong

    // Its width follows what it shows; when numbers arrive it grows smoothly, but not when
    // the chat or the dock's form changes (the dock jumps then).
    readonly property real target: measure(parts)
    property string shownFor: ""
    width: target
    height: 26
    property QtObject owner: null // (its form: read from the dock itself, which is up to date first)
    function formKey() { return backend.threadId + "|" + (owner ? owner.level : 0) }
    onTargetChanged: {
        const key = formKey()
        if (key === shownFor && visible) { grow.to = target; grow.restart() }
        else { grow.stop(); width = target }
        shownFor = key
    }
    Component.onCompleted: shownFor = formKey()
    NumberAnimation { id: grow; target: chip; property: "width"; duration: Ui.normal; easing.type: Easing.OutCubic }

    radius: Math.min(13, Math.max(Ui.radius, Ui.smallRadius, 4))
    color: active ? Ui.accentSoft : hovered ? Ui.selection : dim || flat ? "transparent" : Ui.surface
    Behavior on color { enabled: chip.animate; ColorAnimation { duration: Ui.fast } }
    // the border; flash() takes it to the accent and back once (new numbers, the panel closed)
    property color edge: active ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.55) : flat ? "transparent" : Ui.line
    Behavior on edge { enabled: chip.animate; ColorAnimation { duration: Ui.fast } }
    property real lit: 0
    border.width: 1
    border.color: lit > 0 ? Qt.tint(edge, Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, lit)) : edge
    function flash() { flashAnim.restart() }
    SequentialAnimation {
        id: flashAnim
        NumberAnimation { target: chip; property: "lit"; to: 1; duration: Ui.slow; easing.type: Easing.OutCubic }
        NumberAnimation { target: chip; property: "lit"; to: 0; duration: Ui.slow; easing.type: Easing.InCubic }
    }
    clip: true

    // Right to left the row is mirrored, but "+42 −7" is a number pair that reads left to
    // right: its two parts change places in the model, so the mirror puts them back.
    readonly property var shown: {
        if (line.effectiveLayoutDirection !== Qt.RightToLeft) return parts
        const out = parts.slice()
        for (let i = 0; i + 1 < out.length; ++i)
            if (out[i].kind === "plus" && out[i + 1].kind === "minus") { const p = out[i]; out[i] = out[i + 1]; out[i + 1] = p; ++i }
        return out
    }
    Row {
        id: line
        objectName: "dockChipRow"
        anchors.centerIn: parent
        spacing: 6
        Repeater {
            model: chip.shown
            delegate: Item {
                required property var modelData
                readonly property bool isIcon: !!modelData.icon
                anchors.verticalCenter: parent ? parent.verticalCenter : undefined
                implicitWidth: isIcon ? ic.width : Math.ceil(tx.implicitWidth)
                implicitHeight: 26
                width: implicitWidth
                height: 26
                Icon {
                    id: ic
                    visible: parent.isIcon
                    anchors.centerIn: parent
                    name: parent.isIcon ? modelData.icon : ""
                    size: modelData.size || 14
                    color: modelData.tint !== undefined ? Ui.ink(modelData.tint) : chip.ink
                }
                Text {
                    id: tx
                    visible: !parent.isIcon
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: parent.isIcon ? "" : modelData.text
                    readonly property string kind: modelData.kind || "label"
                    font.pixelSize: kind === "plus" || kind === "minus" ? Ui.fontSmall : Ui.fontSmall + 1
                    font.family: kind === "plus" || kind === "minus" ? Ui.mono : Qt.application.font.family
                    font.weight: kind === "num" ? Font.DemiBold : Font.Normal
                    color: kind === "plus" ? Ui.ink(Ui.ok) : kind === "minus" ? Ui.ink(Ui.bad)
                         : modelData.tint !== undefined ? Ui.ink(modelData.tint)
                         : kind === "num" ? chip.numInk : chip.ink
                    Behavior on color { enabled: chip.animate; ColorAnimation { duration: Ui.fast } }
                }
            }
        }
    }

    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: chip.clicked() }
    Accessible.role: Accessible.Button
    Accessible.name: chip.tip
    Accessible.onPressAction: chip.clicked()
    // plain text, whatever it holds (repository names); long ones wrap
    ToolTip {
        id: tt
        visible: chip.hovered && chip.tip !== ""
        delay: 400
        text: chip.tip
        width: Math.min(implicitWidth, 440)
        // (in the theme's own colours: in the compact forms this is the only label, so it must
        //  read on a light theme too)
        contentItem: Text { text: tt.text; textFormat: Text.PlainText; font: tt.font; wrapMode: Text.Wrap; color: Ui.strong; lineHeight: 1.1 }
        background: Rectangle { color: Ui.raised; border.color: Ui.line; radius: Math.max(Ui.smallRadius, 4) }
    }
}
