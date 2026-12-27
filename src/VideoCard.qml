import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts

// A video the agent made (an artifact of kind video), in the transcript: its poster with a play
// disc and its length, then the artifact's own strip. A click (or Enter) opens the video viewer;
// nothing plays here. The poster is a small picture the server keeps with each version; until it
// comes (or when it can't), a film icon on the surface stands in, and the card still opens.
// Notes written on it and not sent yet say so in the strip.
Rectangle {
    id: card
    property string artifactId: ""
    property int version: 0
    property string title: ""
    property string status: "" // created | updated
    property real maxWidth: 560
    // the version's manifest, once read (null until then, or when it isn't one)
    property var man: null
    readonly property string posterSha: man && man.poster ? man.poster.sha || "" : ""
    readonly property real posterAspect: man && man.poster && man.poster.w > 0 ? man.poster.h / man.poster.w : 9 / 16
    readonly property int drafts: (backend.videoNotesRev, backend.videoDraftCount(artifactId))
    objectName: "videoCard"
    width: Math.min(maxWidth, 560)
    implicitWidth: width
    implicitHeight: posterBox.height + 54
    radius: Ui.cardCorner
    color: hover.hovered ? Ui.raised : Ui.surface
    border.color: activeFocus ? Ui.accent : hover.hovered ? Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.6) : Ui.line
    Behavior on color { ColorAnimation { duration: Ui.fast } }
    Behavior on border.color { ColorAnimation { duration: Ui.fast } }
    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Video: %1. Open").arg(title)
    Accessible.onPressAction: open()
    Keys.onReturnPressed: open()
    Keys.onEnterPressed: open()
    Keys.onSpacePressed: open()

    function open() { backend.openArtifact(artifactId, 0, false, true) }

    Component.onCompleted: load()
    onArtifactIdChanged: load()
    onVersionChanged: load()
    function load() {
        if (artifactId === "")
            return
        const key = artifactId + "@" + version
        const known = Ui.videoManifests[key]
        if (known) {
            man = known
            return
        }
        const id = artifactId, v = version
        // (one the server no longer has turns into the "deleted" row: Backend::fetchArtifact)
        backend.fetchArtifact(id, v, (err, a) => {
            if (err || !a || id !== card.artifactId || v !== card.version)
                return
            const m = Ui.videoManifest(a.content)
            if (!m)
                return
            Ui.videoManifests[key] = m
            card.man = m
        })
    }

    Item { // the poster, its top corners rounded as the card's
        id: posterBox
        x: 1; y: 1
        width: parent.width - 2
        height: Math.min(Math.round(width * 9 / 16), 360)
        Rectangle { // (a vertical video stands on the app's background, letterboxed)
            anchors.fill: parent
            topLeftRadius: card.radius - 1
            topRightRadius: card.radius - 1
            color: poster.status === Image.Ready ? Ui.bg : Ui.surface
        }
        Icon {
            anchors.centerIn: parent
            name: "film"
            size: 28
            color: Ui.muted
            visible: poster.status !== Image.Ready
        }
        Image {
            id: poster
            objectName: "videoCardPoster"
            anchors.fill: parent
            source: card.posterSha !== "" ? backend.posterUrl(card.posterSha) : ""
            fillMode: Image.PreserveAspectFit
            sourceSize.width: Math.round(parent.width * 2)
            asynchronous: true
            visible: software && status === Image.Ready
            readonly property bool software: GraphicsInfo.api === GraphicsInfo.Software
        }
        MultiEffect { // (the GPU's: rounded top corners; the software renderer shows it square)
            visible: !poster.software && poster.status === Image.Ready
            anchors.fill: poster
            source: poster
            maskEnabled: true
            maskSource: mask
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1.0
        }
        Item {
            id: mask
            anchors.fill: parent
            layer.enabled: !poster.software
            layer.smooth: true
            visible: false
            Rectangle { anchors.fill: parent; topLeftRadius: card.radius - 1; topRightRadius: card.radius - 1; color: "black" }
        }
        Rectangle { // play: fixed colours, it sits on the picture whatever the theme
            anchors.centerIn: parent
            width: 48; height: 48; radius: height / 2
            color: Qt.rgba(0, 0, 0, 0.55)
            scale: hover.hovered ? 1.06 : 1
            Behavior on scale { NumberAnimation { duration: Ui.fast; easing.type: Easing.OutCubic } }
            Icon { anchors.centerIn: parent; anchors.horizontalCenterOffset: 2; name: "play"; size: 22; color: "white" }
        }
        Rectangle { // the length
            objectName: "videoCardDuration"
            visible: !!card.man
            anchors.right: parent.right; anchors.bottom: parent.bottom
            anchors.margins: 8
            width: lengthText.implicitWidth + 12
            height: lengthText.implicitHeight + 6
            radius: Ui.thumbCorner
            color: Qt.rgba(0, 0, 0, 0.6)
            Text {
                id: lengthText
                anchors.centerIn: parent
                textFormat: Text.PlainText
                text: card.man ? Ui.clock(card.man.duration * 1000) : ""
                color: "white"
                font.family: Ui.mono
                font.pixelSize: Ui.fontSmall
            }
        }
    }
    Rectangle { x: 1; y: posterBox.height + 1; width: parent.width - 2; height: 1; color: Ui.line }

    RowLayout { // the artifact's strip, as for any artifact
        x: 12
        y: posterBox.height + 1
        width: parent.width - 24
        height: 54
        spacing: 12
        Rectangle {
            implicitWidth: 30; implicitHeight: 30
            radius: Ui.rowCorner
            color: "transparent"
            Icon { anchors.centerIn: parent; name: "film"; size: 19; color: Ui.text }
        }
        Column {
            Layout.fillWidth: true
            spacing: 2
            Text { textFormat: Text.PlainText; text: card.title; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold; elide: Text.ElideRight; width: parent.width }
            Text {
                objectName: "videoCardLine"
                width: parent.width
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: [qsTr("Video"), qsTr("version %1").arg(card.version), card.status === "created" ? qsTr("new") : qsTr("updated")]
                          .concat(card.drafts > 0 ? [qsTr("%n change(s) not sent", "", card.drafts)] : []).join(" · ")
                color: Ui.muted; font.pixelSize: Ui.fontSmall
            }
        }
        Row {
            spacing: 2
            Text { anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText; text: qsTr("Open"); color: Ui.accentInk; font.pixelSize: Ui.fontSmall }
            Icon { anchors.verticalCenter: parent.verticalCenter; name: "chevron-right"; size: 14; color: Ui.accentInk }
        }
    }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: card.open() }
}
