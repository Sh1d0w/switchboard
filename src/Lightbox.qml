import QtQuick
import QtQuick.Controls
import Switchboard

// Full-window picture viewer, on a message's pictures: prev/next (buttons, Left/Right), "2 / 5",
// the picture's name and caption under it; zoom with the wheel, a pinch, the top bar's buttons
// or +/- (0: fit, 1: actual size), double-click to a readable size and back; pan with a drag or
// Up/Down, PgUp/PgDn, Home/End when zoomed; a tap on the picture folds the bars away and back.
// Only a click on the dark background (or Esc, in Main, or the x) closes it: clicks on the
// picture and the bars don't. Download (beside the x) saves a picture that is on the server as
// its original file (saveImage: Main's ImageSaver).
// items: [{sha, name, caption, mime} or {url, name}] (a url when it isn't on the server yet)
//
// A chat's video enlarged (VideoPlayer's Enlarge) shows here too, as a player filling the view
// (VideoPlayer, large): it goes on from where the small one was ({localUrl, position, playing}
// with the item), Space plays and pauses, Left/Right seek 5 s (a lone video), F or the bar's
// button make the window fullscreen for it; Download saves the file.
Rectangle {
    id: box
    signal saveImage(var item)
    property var items: []
    property int index: 0
    property bool shown: false
    property bool barsVisible: true // (a tap on the picture folds the bars away, and back)
    readonly property int count: items ? items.length : 0
    readonly property var current: count > 0 ? items[Math.max(0, Math.min(index, count - 1))] : ({})
    readonly property bool isVideo: Ui.isVideo(current.mime || "")
    readonly property string url: isVideo ? "" : current.url ? current.url : current.sha ? backend.pictureUrl(current.sha) : ""
    readonly property string caption: current.caption || ""
    // zoom (1 = fit) and pan (px, from the middle)
    property real zoom: 1
    property real panX: 0
    property real panY: 0
    readonly property bool ready: !isVideo && pic.status === Image.Ready && pic.implicitWidth > 0
    readonly property real fitScale: ready ? pic.paintedWidth / pic.implicitWidth : 0 // of its own size, at fit
    readonly property real actualZoom: fitScale > 0 ? 1 / fitScale : 1
    // (from the picture's own size: a long one is a few percent of it at fit)
    readonly property real minZoom: Math.min(1, actualZoom)
    readonly property real maxZoom: Math.max(6, 4 * actualZoom)
    // a double-click's: 2.5x, or for a long picture as far as fills the view across, at most its own size
    readonly property real readZoom: !ready ? 1
        : Math.max(2.5, Math.min(actualZoom, Math.max(view.width / pic.paintedWidth, view.height / pic.paintedHeight)))

    // the keys go to the viewer while it shows (a focused composer would keep Left/Right),
    // and back to whatever had them before
    property Item returnFocus: null
    function show(list, at) {
        items = list || []
        index = Math.max(0, Math.min(at || 0, count - 1))
        resetZoom()
        barsVisible = true
        if (!shown) returnFocus = box.Window.activeFocusItem
        shown = true
        box.forceActiveFocus()
    }
    function hide() {
        if (!shown) return
        foldTimer.stop()
        if (wasVisibility >= 0) // (the viewer made it fullscreen: a window that was so before stays so)
            setFullscreen(false)
        wasVisibility = -1
        shown = false
        if (returnFocus && box.activeFocus) returnFocus.forceActiveFocus()
        returnFocus = null
    }
    // fullscreen (a video): the window's own state (read from it: the compositor's key changes it
    // too, and a state kept beside it went stale), given back as it was when the viewer closes
    readonly property bool fullscreen: box.Window.visibility === Window.FullScreen
    property int wasVisibility: -1 // what the window was before the viewer made it fullscreen (-1: it didn't)
    function setFullscreen(on) {
        const w = box.Window.window
        if (!w || on === fullscreen)
            return
        if (on) {
            wasVisibility = w.visibility
            w.visibility = Window.FullScreen
        } else { // (a window that was fullscreen before the viewer: F and the button leave it, as they say)
            w.visibility = wasVisibility >= 0 && wasVisibility !== Window.FullScreen ? wasVisibility : Window.Windowed
            wasVisibility = -1
        }
    }
    function next() { if (index < count - 1) { index++; resetZoom() } }
    function prev() { if (index > 0) { index--; resetZoom() } }
    function resetZoom() { zoom = 1; panX = 0; panY = 0 }
    function zoomTo(z) { zoomAt(z, Qt.point(stage.width / 2, stage.height / 2)) }
    function zoomIn() { zoomTo(zoom * 1.25) }
    function zoomOut() { zoomTo(zoom / 1.25) }
    function panBy(dy) { panY += dy; clampPan() }
    // pan kept so the picture never leaves more than the empty margin it had at fit
    function clampPan() {
        const mx = Math.max(0, (pic.paintedWidth * zoom - view.width) / 2)
        const my = Math.max(0, (pic.paintedHeight * zoom - view.height) / 2)
        panX = Math.max(-mx, Math.min(mx, panX))
        panY = Math.max(-my, Math.min(my, panY))
    }
    // zoom to z keeping the point p (in stage's coordinates) where it is
    function zoomAt(z, p) {
        if (!ready) return
        z = Math.max(minZoom, Math.min(maxZoom, z))
        const cx = stage.width / 2 + panX, cy = stage.height / 2 + panY // the picture's middle
        panX += (p.x - cx) * (1 - z / zoom)
        panY += (p.y - cy) * (1 - z / zoom)
        zoom = z
        clampPan()
    }
    function refit() { zoom = Math.max(minZoom, Math.min(maxZoom, zoom)); clampPan() } // (the window changed size)
    property real lastFit: 0
    onFitScaleChanged: { // a zoomed picture keeps its size on screen, so what was being read stays in the middle
        if (zoom !== 1 && lastFit > 0 && fitScale > 0) zoom *= lastFit / fitScale
        lastFit = fitScale
    }
    onVisibleChanged: if (!visible && !shown) items = [] // (a long picture is a lot of memory to keep)
    // whether a point (in box's coordinates) is on the picture as shown
    function onPicture(p) {
        if (isVideo) {
            const v = videoLoader.item
            return !!v && v.contains(v.mapFromItem(box, p.x, p.y))
        }
        const img = ready ? pic : small
        if (img.status !== Image.Ready && pic.status !== Image.Loading) return false
        const q = pic.mapFromItem(box, p.x, p.y)
        // (at least 200 px in the middle: one still loading has no size, a long one is a sliver at fit)
        const w = Math.max(img.paintedWidth, 200 / zoom), h = Math.max(img.paintedHeight, 200 / zoom)
        return Math.abs(q.x - pic.width / 2) <= w / 2 && Math.abs(q.y - pic.height / 2) <= h / 2
    }
    function onBar(p) {
        if (!barsVisible) // (folded: the strip is backdrop or picture again, not a control)
            return false
        return p.y < topBar.y + topBar.height || p.y > bottomBar.y || (prevBtn.visible && prevBtn.contains(prevBtn.mapFromItem(box, p.x, p.y)))
               || (nextBtn.visible && nextBtn.contains(nextBtn.mapFromItem(box, p.x, p.y)))
    }

    anchors.fill: parent
    color: Qt.rgba(0, 0, 0, 0.86)
    opacity: shown ? 1 : 0
    visible: opacity > 0
    z: 200
    Behavior on opacity { NumberAnimation { duration: Ui.normal } }

    Item { // between the bars, the window's full width: the pan and the pinch
        id: stage
        anchors.fill: parent
        anchors.topMargin: topBar.height
        anchors.bottomMargin: bottomBar.height
        onWidthChanged: Qt.callLater(box.refit)
        onHeightChanged: Qt.callLater(box.refit)
        Item { // where the picture goes at fit: clear of the arrows
            id: view
            anchors.fill: parent
            anchors.leftMargin: 64
            anchors.rightMargin: 64
            Image { // the chat tile's decode, until the picture is drawn
                id: small
                objectName: "lightboxSmall"
                anchors.fill: pic
                source: box.shown && pic.opacity < 1 ? box.url : ""
                sourceSize.width: Ui.tileDecode
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                transform: [
                    Scale { origin.x: small.width / 2; origin.y: small.height / 2; xScale: box.zoom; yScale: box.zoom },
                    Translate { x: box.panX; y: box.panY }
                ]
                scale: pic.scale
                visible: pic.visible
            }
            Image {
                id: pic
                objectName: "lightboxImage"
                anchors.fill: parent
                anchors.margins: 8
                source: box.url
                // (its own size: a sourceSize would also scale a smaller picture up to it)
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                mipmap: true // (a long picture at fit is far below its own size)
                transform: [
                    Scale { origin.x: pic.width / 2; origin.y: pic.height / 2; xScale: box.zoom; yScale: box.zoom },
                    Translate { x: box.panX; y: box.panY }
                ]
                visible: !box.isVideo
                opacity: status === Image.Ready ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: Ui.fast } }
                scale: box.shown ? 1 : 0.96
                Behavior on scale { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } }
            }
            Spinner { anchors.centerIn: parent; size: 22; running: box.shown && pic.status === Image.Loading && small.status !== Image.Ready }
            Column {
                objectName: "lightboxError"
                anchors.centerIn: parent
                spacing: 10
                visible: !box.isVideo && pic.status === Image.Error
                Icon { anchors.horizontalCenter: parent.horizontalCenter; name: "circle-alert"; size: 22; color: "white" }
                Text {
                    textFormat: Text.PlainText
                    text: qsTr("This picture couldn't be loaded")
                    color: "white"
                    font.pixelSize: Ui.fontBody
                }
            }
            Loader { // a video: the player, its own shape fitted in the view
                id: videoLoader
                objectName: "lightboxVideo"
                anchors.centerIn: parent
                readonly property real aspect: item && item.aspect > 0 ? item.aspect : 0.625
                readonly property real roomW: parent.width - 16
                readonly property real roomH: parent.height - 16
                width: Math.min(roomW, roomH / aspect)
                height: width * aspect
                active: box.shown && box.isVideo
                sourceComponent: VideoPlayer {
                    large: true
                    sha: box.current.sha || ""
                    name: box.current.name || ""
                    mime: box.current.mime || "video/mp4"
                    poster: box.current.poster || null
                    localUrl: box.current.localUrl || ""
                    startAt: box.current.position || 0
                    autoplay: !!box.current.playing
                    fullscreen: box.fullscreen
                    onFullscreenRequested: (on) => box.setFullscreen(on)
                }
            }
        }
        PinchHandler { // (a touchpad's pinch)
            target: null
            enabled: !box.isVideo
            property real startZoom: 1
            onActiveChanged: if (active) startZoom = box.zoom
            onActiveScaleChanged: box.zoomAt(startZoom * activeScale, centroid.position)
        }
        DragHandler { // pan, when zoomed in
            target: null
            enabled: box.zoom > 1 && !box.isVideo
            property real startX: 0
            property real startY: 0
            onActiveChanged: if (active) { startX = box.panX; startY = box.panY }
            onTranslationChanged: if (active) { box.panX = startX + translation.x; box.panY = startY + translation.y; box.clampPan() }
            cursorShape: active ? Qt.ClosedHandCursor : Qt.OpenHandCursor
        }
    }

    WheelHandler { // (everywhere, a video and the bars too: the chat under the viewer doesn't scroll)
        id: wheel
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad // (TranscriptWheel says why, and its rule for the delta)
        onWheel: (event) => {
            const p = wheel.point.position
            const touch = event.phase !== Qt.NoScrollPhase && event.pixelDelta.y !== 0
            const by = touch ? Math.pow(1.004, event.pixelDelta.y) : Math.pow(1.0015, event.angleDelta.y)
            if (!box.isVideo && !box.onBar(p)) box.zoomAt(box.zoom * by, stage.mapFromItem(box, p.x, p.y))
        }
    }

    TapHandler { // the background closes it; a double-click on the picture zooms; a lone tap folds the bars
        // (it takes the press, so nothing under the viewer gets it too: a tap on the video
        // started the chat's player under it as well; the player's own tap still sees it)
        gesturePolicy: TapHandler.ReleaseWithinBounds
        onTapped: (point) => {
            const onPic = box.onPicture(point.position)
            const onBarHit = box.onBar(point.position)
            if (onPic && !onBarHit && !box.isVideo)
                foldTimer.restart() // (a lone tap toggles the bars once the double-tap window has passed)
            else if (!onPic && !onBarHit)
                box.hide()
        }
        onDoubleTapped: (point) => {
            foldTimer.stop() // (a double tap is the zoom's, not the fold's)
            if (box.isVideo || box.onBar(point.position) || !box.onPicture(point.position)) return
            if (box.zoom > 1) box.resetZoom()
            else box.zoomAt(box.readZoom, stage.mapFromItem(box, point.position.x, point.position.y))
        }
    }
    Timer { // the double-tap window: the fold waits it out so a double tap only zooms (as Android's does)
        id: foldTimer
        interval: Qt.styleHints.mouseDoubleClickInterval
        repeat: false
        onTriggered: box.barsVisible = !box.barsVisible
    }

    Rectangle { // top: where it is in the set, the zoom, and close
        id: topBar
        anchors.left: parent.left
        anchors.right: parent.right
        height: 52
        color: Qt.rgba(0, 0, 0, 0.82) // (a zoomed picture goes under it)
        opacity: box.barsVisible ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Ui.fast } }
        Rectangle {
            anchors.centerIn: parent
            visible: box.count > 1
            width: counter.implicitWidth + 20
            height: 26
            radius: height / 2
            color: Qt.rgba(0, 0, 0, 0.5)
            Text {
                id: counter
                objectName: "lightboxCounter"
                anchors.centerIn: parent
                text: qsTr("%1 / %2").arg(box.index + 1).arg(box.count)
                color: "white" // (over the dark backdrop, whatever the theme)
                font.pixelSize: Ui.fontBody
                font.weight: Font.DemiBold
            }
        }
        RoundButton {
            id: closeBtn
            objectName: "lightboxClose"
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            enabled: box.barsVisible
            icon: "x"
            tip: qsTr("Close"); keys: "Esc"
            onClicked: box.hide()
        }
        Rectangle {
            anchors.right: downloadBtn.visible ? downloadBtn.left : closeBtn.left
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            visible: !box.isVideo
            width: zoomRow.width
            height: 40
            radius: height / 2
            color: closeBtn.rest
            Row {
                id: zoomRow
                RoundButton {
                    objectName: "lightboxZoomOut"
                    flat: true
                    enabled: box.barsVisible && box.ready && box.zoom > box.minZoom
                    icon: "minus"
                    tip: qsTr("Zoom out"); keys: "-"
                    onClicked: box.zoomOut()
                }
                RoundButton {
                    objectName: "lightboxActual"
                    flat: true
                    width: 56
                    enabled: box.barsVisible && box.ready
                    label: box.ready ? Math.round(box.zoom * box.fitScale * 100) + "%" : ""
                    tip: qsTr("Actual size"); keys: "1"
                    Accessible.name: qsTr("Zoom %1, actual size").arg(label)
                    onClicked: box.zoomTo(box.actualZoom)
                }
                RoundButton {
                    objectName: "lightboxZoomIn"
                    flat: true
                    enabled: box.barsVisible && box.ready && box.zoom < box.maxZoom
                    icon: "plus"
                    tip: qsTr("Zoom in"); keys: "+"
                    onClicked: box.zoomIn()
                }
                RoundButton {
                    objectName: "lightboxFit"
                    flat: true
                    enabled: box.barsVisible && box.ready && box.zoom !== 1
                    icon: "maximize"
                    tip: qsTr("Fit"); keys: "0"
                    onClicked: box.resetZoom()
                }
            }
        }
        RoundButton {
            id: downloadBtn
            objectName: "lightboxDownload"
            anchors.right: closeBtn.left
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            visible: !!box.current.sha
            enabled: box.barsVisible
            icon: save.icon
            tip: save.tip
            onClicked: save.click(() => box.saveImage(box.current))
            SaveState { id: save; file: box.current; size: 32; tint: "white"; track: Qt.rgba(1, 1, 1, 0.3) }
        }
    }

    RoundButton {
        id: prevBtn
        objectName: "lightboxPrev"
        anchors.left: parent.left
        anchors.leftMargin: 14
        anchors.verticalCenter: stage.verticalCenter
        visible: box.count > 1
        enabled: box.barsVisible && box.index > 0
        opacity: !box.barsVisible ? 0 : (box.index > 0 ? 1 : 0.35)
        Behavior on opacity { NumberAnimation { duration: Ui.fast } }
        icon: "chevron-left"
        tip: qsTr("Previous"); keys: "Left"
        onClicked: box.prev()
    }
    RoundButton {
        id: nextBtn
        objectName: "lightboxNext"
        anchors.right: parent.right
        anchors.rightMargin: 14
        anchors.verticalCenter: stage.verticalCenter
        visible: box.count > 1
        enabled: box.barsVisible && box.index < box.count - 1
        opacity: !box.barsVisible ? 0 : (box.index < box.count - 1 ? 1 : 0.35)
        Behavior on opacity { NumberAnimation { duration: Ui.fast } }
        icon: "chevron-right"
        tip: qsTr("Next"); keys: "Right"
        onClicked: box.next()
    }

    Rectangle { // bottom: the picture's name and what the agent said it shows
        id: bottomBar
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: barCol.height + 24
        color: Qt.rgba(0, 0, 0, 0.82)
        opacity: box.barsVisible ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Ui.fast } }
        Column {
            id: barCol
            anchors.horizontalCenter: parent.horizontalCenter
            y: 12
            width: Math.min(parent.width - 48, 860)
            spacing: 4
            Text {
                objectName: "lightboxName"
                width: parent.width
                textFormat: Text.PlainText
                text: box.current.name || ""
                visible: text !== ""
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideMiddle
                color: "white"
                font.pixelSize: Ui.fontBody
                font.weight: Font.DemiBold
            }
            Flickable { // a long caption scrolls, within 30% of the window
                width: parent.width
                height: Math.min(captionText.implicitHeight, box.height * 0.3)
                visible: box.caption !== ""
                contentHeight: captionText.implicitHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                Text {
                    id: captionText
                    objectName: "lightboxCaption"
                    width: parent.width
                    textFormat: Text.PlainText
                    text: box.caption
                    wrapMode: Text.Wrap
                    horizontalAlignment: lineCount > 1 ? Text.AlignLeft : Text.AlignHCenter
                    color: Qt.rgba(1, 1, 1, 0.82)
                    font.pixelSize: Ui.fontBody
                }
            }
        }
    }

    Keys.onLeftPressed: box.isVideo && box.count === 1 && videoLoader.item ? videoLoader.item.seekBy(-5000) : box.prev()
    Keys.onRightPressed: box.isVideo && box.count === 1 && videoLoader.item ? videoLoader.item.seekBy(5000) : box.next()
    Keys.onSpacePressed: if (box.isVideo && videoLoader.item) videoLoader.item.toggle()
    Keys.onPressed: (e) => {
        if (e.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) return
        if (box.isVideo) {
            if (e.key !== Qt.Key_F) return
            box.setFullscreen(!box.fullscreen)
        } else if (e.key === Qt.Key_Plus || e.key === Qt.Key_Equal) box.zoomIn()
        else if (e.key === Qt.Key_Minus) box.zoomOut()
        else if (e.key === Qt.Key_0) box.resetZoom()
        else if (e.key === Qt.Key_1) box.zoomTo(box.actualZoom)
        else if (e.key === Qt.Key_Up) box.panBy(80)
        else if (e.key === Qt.Key_Down) box.panBy(-80)
        else if (e.key === Qt.Key_PageUp) box.panBy(view.height * 0.9)
        else if (e.key === Qt.Key_PageDown) box.panBy(-view.height * 0.9)
        else if (e.key === Qt.Key_Home) box.panBy(Infinity)
        else if (e.key === Qt.Key_End) box.panBy(-Infinity)
        else return
        e.accepted = true
    }

    // a round button over the dark backdrop (white, whatever the theme)
    component RoundButton: Rectangle {
        id: rb
        property string icon: ""
        property string label: "" // (in the icon's place)
        property string tip: ""
        property string keys: ""
        property bool flat: false // (one of a group on its own ground)
        readonly property color rest: Qt.rgba(0.17, 0.17, 0.17, 0.85) // (shows on a white picture too)
        signal clicked()
        width: 40; height: 40; radius: height / 2
        color: rbHover.hovered && rb.enabled ? Qt.rgba(0.32, 0.32, 0.32, 0.95) : flat ? "transparent" : rest
        opacity: enabled ? 1 : 0.35
        Behavior on color { ColorAnimation { duration: Ui.fast } }
        Icon { anchors.centerIn: parent; visible: rb.icon !== ""; name: rb.icon; size: 20; color: "white" }
        Text {
            anchors.centerIn: parent
            textFormat: Text.PlainText
            text: rb.label
            color: "white"
            font.pixelSize: Ui.fontBody
        }
        HoverHandler { id: rbHover; cursorShape: rb.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor }
        TapHandler { enabled: rb.enabled; gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: rb.clicked() }
        Tip.shown: rbHover.hovered && rb.tip !== ""
        Tip.text: rb.tip
        Tip.keys: rb.keys
        Accessible.role: Accessible.Button
        Accessible.name: rb.tip
        Accessible.onPressAction: if (rb.enabled) rb.clicked()
    }
}
