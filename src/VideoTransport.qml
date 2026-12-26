import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia
import Switchboard

// The video viewer's transport bar (48 px, under the stage): play, a frame back and forward (held,
// 8 a second), the time (a click lets a time be typed: Enter goes there), the scrubber with the
// notes' dots and the marked range, the speed (the voice's pitch is kept), the volume (a click
// mutes; hovering shows its slider) and fullscreen. Disabled until the preview is in.
Rectangle {
    id: tb
    required property var viewer
    required property var stage
    readonly property bool ready: viewer.previewUrl !== "" && stage.ready
    implicitHeight: 48
    color: viewer.fullscreen ? Qt.rgba(0, 0, 0, 0.7) : Ui.sidebar
    Rectangle { visible: !tb.viewer.fullscreen; width: parent.width; height: 1; color: Ui.line }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        spacing: 8
        enabled: tb.ready

        IconButton {
            objectName: "videoPlay"
            implicitWidth: 32; implicitHeight: 32
            icon: tb.stage.playing ? "pause" : "play"
            iconSize: 18
            tint: tb.viewer.fullscreen ? "white" : Ui.text
            tip: tb.stage.playing ? qsTr("Pause") : qsTr("Play"); keys: "Space"
            onClicked: { tb.viewer.blurField(); tb.stage.toggle() }
            opacity: enabled ? 1 : 0.4
        }
        StepButton { objectName: "videoStepBack"; icon: "step-back"; by: -1; tip: qsTr("One frame back"); keys: "," }
        StepButton { objectName: "videoStepForward"; icon: "step-forward"; by: 1; tip: qsTr("One frame forward"); keys: "." }

        Item { // the time; a click: type one
            id: timeBox
            objectName: "videoTime"
            implicitWidth: timeMetrics.width + 12
            implicitHeight: 28
            readonly property string total: Ui.videoClock(tb.viewer.duration)
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Time: type one to go there")
            Accessible.onPressAction: timeBox.edit()
            function edit() {
                timeField.text = Ui.videoClock(tb.stage.time)
                timeField.visible = true
                timeField.forceActiveFocus()
                timeField.selectAll()
            }
            TextMetrics { id: timeMetrics; font.family: Ui.mono; font.pixelSize: Ui.fontSmall; text: timeBox.total.replace(/[0-9]/g, "0") + " / " + timeBox.total.replace(/[0-9]/g, "0") }
            Text {
                anchors.centerIn: parent
                visible: !timeField.visible
                textFormat: Text.PlainText
                text: Ui.videoClock(tb.stage.time) + " / " + timeBox.total
                color: tb.viewer.fullscreen ? "white" : Ui.text
                font.family: Ui.mono
                font.pixelSize: Ui.fontSmall
                opacity: tb.ready ? 1 : 0.5
            }
            HoverHandler { cursorShape: Qt.IBeamCursor }
            TapHandler { onTapped: timeBox.edit() }
            TextField {
                id: timeField
                objectName: "videoTimeField"
                visible: false
                anchors.fill: parent
                font.family: Ui.mono
                font.pixelSize: Ui.fontSmall
                color: Ui.strong
                leftPadding: 6; rightPadding: 6; topPadding: 0; bottomPadding: 0
                verticalAlignment: TextInput.AlignVCenter
                selectionColor: Ui.selection
                background: Rectangle { radius: 4; color: Ui.bg; border.color: Ui.accent }
                onActiveFocusChanged: if (!activeFocus) visible = false
                Keys.onPressed: (e) => {
                    if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) {
                        const t = tb.parseTime(text)
                        if (t >= 0) tb.stage.seekTime(Math.min(t, tb.viewer.duration))
                        visible = false
                        tb.viewer.contentItem.forceActiveFocus()
                        e.accepted = true
                    } else if (e.key === Qt.Key_Escape) {
                        visible = false
                        tb.viewer.contentItem.forceActiveFocus()
                        e.accepted = true
                    }
                }
            }
        }

        VideoScrubber {
            id: scrubber
            objectName: "videoScrubber"
            Layout.fillWidth: true
            Layout.preferredHeight: 24
            duration: tb.viewer.duration
            position: tb.stage.time
            rangeFrom: tb.viewer.rangeFrom
            rangeTo: tb.viewer.rangeTo
            rangeMode: tb.viewer.rangeMode
            notes: tb.viewer.drafts.map((n, i) => ({ n: i + 1, at: n.at, to: n.to }))
            chapters: tb.viewer.man ? tb.viewer.man.chapters || [] : []
            onSeek: (t, final) => {
                tb.viewer.blurField()
                if (tb.stage.playing && !final) tb.stage.player.pause()
                tb.stage.seekTime(t)
            }
            onNoteClicked: (i) => tb.viewer.seekNote(i, true)
            onRangeMarked: tb.viewer.rangeMode = false // (the handles change it from here)
            onRangeEdited: (from, to) => {
                tb.viewer.rangeFrom = tb.viewer.onGrid(from)
                tb.viewer.rangeTo = tb.viewer.onGrid(to)
            }
        }

        Item { // the speed
            implicitWidth: speedText.implicitWidth + 16
            implicitHeight: 28
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Speed: %1").arg(speedText.text)
            Accessible.onPressAction: speedMenu.open()
            Rectangle { anchors.fill: parent; radius: Ui.smallRadius; color: speedHover.hovered || speedMenu.visible ? Ui.selection : "transparent" }
            Text {
                id: speedText
                objectName: "videoSpeed"
                anchors.centerIn: parent
                textFormat: Text.PlainText
                text: tb.speedLabel(tb.stage.player.playbackRate)
                color: tb.viewer.fullscreen ? "white" : Ui.text
                font.family: Ui.mono
                font.pixelSize: Ui.fontSmall
            }
            HoverHandler { id: speedHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: { tb.viewer.blurField(); speedMenu.open() } }
            Tip.shown: speedHover.hovered && !speedMenu.visible
            Tip.text: qsTr("Speed: J slower, L faster")
            Popup {
                id: speedMenu
                objectName: "videoSpeedMenu"
                y: -height - 6
                x: parent.width - width
                width: 90
                padding: 4
                focus: true // (its Esc closes it, not the viewer under it)
                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
                background: Rectangle { radius: Math.max(Ui.radius, 8); color: Ui.raised; border.color: Ui.line }
                contentItem: Column {
                    spacing: 1
                    Repeater {
                        model: tb.viewer.speeds
                        Rectangle {
                            id: sp
                            required property real modelData
                            width: speedMenu.availableWidth
                            height: 28
                            radius: Math.max(Ui.smallRadius, 5)
                            color: spHover.hovered ? Ui.selection : "transparent"
                            Accessible.role: Accessible.MenuItem
                            Accessible.name: tb.speedLabel(sp.modelData)
                            Accessible.onPressAction: { tb.viewer.setSpeed(sp.modelData); speedMenu.close() }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                x: 10
                                textFormat: Text.PlainText
                                text: tb.speedLabel(sp.modelData)
                                color: tb.stage.player.playbackRate === sp.modelData ? Ui.accent : Ui.strong
                                font.family: Ui.mono
                                font.pixelSize: Ui.fontSmall + 1
                                font.weight: tb.stage.player.playbackRate === sp.modelData ? Font.DemiBold : Font.Normal
                            }
                            Icon { visible: tb.stage.player.playbackRate === sp.modelData; anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; name: "check"; size: 13; color: Ui.accent }
                            HoverHandler { id: spHover; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: { tb.viewer.setSpeed(sp.modelData); speedMenu.close() } }
                        }
                    }
                }
            }
        }

        Item { // the volume: a click mutes, hovering shows the slider to its left
            id: vol
            implicitWidth: 28 + (volOpen ? 88 : 0)
            implicitHeight: 28
            readonly property bool volOpen: volHover.hovered || volSlider.pressed
            Behavior on implicitWidth { NumberAnimation { duration: Ui.fast; easing.type: Easing.OutCubic } }
            clip: true
            HoverHandler { id: volHover }
            Slider {
                id: volSlider
                objectName: "videoVolume"
                Accessible.name: qsTr("Volume")
                anchors.verticalCenter: parent.verticalCenter
                x: 0
                width: 80
                visible: vol.volOpen
                from: 0; to: 1
                value: tb.viewer.audio.muted ? 0 : tb.viewer.audio.volume
                onMoved: {
                    tb.viewer.audio.volume = value
                    tb.viewer.audio.muted = value === 0
                }
            }
            IconButton {
                objectName: "videoMute"
                anchors.right: parent.right
                icon: tb.viewer.audio.muted || tb.viewer.audio.volume === 0 ? "volume-x" : "volume-2"
                tint: tb.viewer.fullscreen ? "white" : Ui.text
                tip: tb.viewer.audio.muted ? qsTr("Unmute") : qsTr("Mute"); keys: "M"
                onClicked: {
                    tb.viewer.blurField()
                    if (tb.viewer.audio.muted || tb.viewer.audio.volume === 0) {
                        tb.viewer.audio.muted = false
                        if (tb.viewer.audio.volume === 0) tb.viewer.audio.volume = 1
                    } else {
                        tb.viewer.audio.muted = true
                    }
                }
            }
        }
        IconButton {
            objectName: "videoFullscreen"
            icon: tb.viewer.fullscreen ? "minimize" : "maximize"
            tint: tb.viewer.fullscreen ? "white" : Ui.text
            tip: tb.viewer.fullscreen ? qsTr("Leave fullscreen") : qsTr("Fullscreen"); keys: "F"
            onClicked: { tb.viewer.blurField(); tb.viewer.fullscreen ? tb.viewer.leaveFullscreen() : tb.viewer.enterFullscreen() }
        }
    }

    function speedLabel(r) { return (r === 0.25 ? "0.25" : r === 0.5 ? "0.5" : r === 1.5 ? "1.5" : String(r)) + "×" }
    // "1:02.5", "62.5", "1:02:03": seconds, or -1
    function parseTime(s) {
        const m = String(s).trim().match(/^(?:(\d+):)?(?:(\d+):)?(\d+(?:\.\d+)?)$/)
        if (!m)
            return -1
        const parts = [m[1], m[2], m[3]].filter(p => p !== undefined).map(Number)
        let t = 0
        for (const p of parts)
            t = t * 60 + p
        return t
    }

    // a frame back or forward; held, 8 a second
    component StepButton: Item {
        id: step
        property string icon: ""
        property string tip: ""
        property string keys: ""
        property int by: 1
        implicitWidth: 28; implicitHeight: 28
        opacity: enabled ? 1 : 0.4
        Accessible.role: Accessible.Button
        Accessible.name: tip
        Accessible.onPressAction: tb.stage.step(by)
        Rectangle { anchors.fill: parent; radius: Ui.smallRadius; color: stepArea.pressed ? Ui.accentSoft : stepArea.containsMouse ? Ui.selection : "transparent" }
        Icon { anchors.centerIn: parent; name: step.icon; size: 16; color: tb.viewer.fullscreen ? "white" : stepArea.containsMouse ? Ui.strong : Ui.text }
        MouseArea {
            id: stepArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onPressed: { tb.viewer.blurField(); tb.stage.step(step.by); hold.interval = 400; hold.start() }
            onReleased: hold.stop()
            onCanceled: hold.stop()
        }
        Timer { id: hold; repeat: true; onTriggered: { interval = 125; tb.stage.step(step.by) } }
        Tip.shown: stepArea.containsMouse && !stepArea.pressed
        Tip.text: tip
        Tip.keys: keys
    }
}
