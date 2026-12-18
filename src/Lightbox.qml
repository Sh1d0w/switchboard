import QtQuick
import QtQuick.Controls

// Full-window picture viewer, on a message's pictures: prev/next (buttons, Left/Right), "2 / 5",
// the picture's name and caption under it; zoom with the wheel or a pinch, double-click for
// 2.5x and back, drag to pan when zoomed; a tap on the picture folds the bars away and back.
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
    readonly property string url: isVideo ? "" : current.url ? current.url : current.sha ? backend.blobUrl(current.sha) : ""
    readonly property string caption: current.caption || ""
    // zoom (1 = fit) and pan (px, from the middle)
    property real zoom: 1
    property real panX: 0
    property real panY: 0
    readonly property real maxZoom: 6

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
    // pan kept so the picture never leaves more than the empty margin it had at fit
    function clampPan() {
        const mx = Math.max(0, (pic.paintedWidth * zoom - view.width) / 2)
        const my = Math.max(0, (pic.paintedHeight * zoom - view.height) / 2)
        panX = Math.max(-mx, Math.min(mx, panX))
        panY = Math.max(-my, Math.min(my, panY))
    }
    // zoom to z keeping the point p (in view's coordinates) where it is
    function zoomAt(z, p) {
        z = Math.max(1, Math.min(maxZoom, z))
        const cx = view.width / 2 + panX, cy = view.height / 2 + panY // the picture's middle
        panX += (p.x - cx) * (1 - z / zoom)
        panY += (p.y - cy) * (1 - z / zoom)
        zoom = z
        clampPan()
    }
    // whether a point (in box's coordinates) is on the picture as shown
    function onPicture(p) {
        if (isVideo) {
            const v = videoLoader.item
            return !!v && v.contains(v.mapFromItem(box, p.x, p.y))
        }
        const q = pic.mapFromItem(box, p.x, p.y)
        const x0 = (pic.width - pic.paintedWidth) / 2, y0 = (pic.height - pic.paintedHeight) / 2
        return pic.status === Image.Ready && q.x >= x0 && q.x <= x0 + pic.paintedWidth && q.y >= y0 && q.y <= y0 + pic.paintedHeight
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

    Item { // where the picture goes: between the bars, clear of the arrows
        id: view
        anchors.fill: parent
        anchors.topMargin: topBar.height
        anchors.bottomMargin: bottomBar.height
        anchors.leftMargin: 64
        anchors.rightMargin: 64
        Image {
            id: pic
            objectName: "lightboxImage"
            anchors.fill: parent
            anchors.margins: 8
            source: box.url
            sourceSize.width: 2560
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            transform: [
                Scale { origin.x: pic.width / 2; origin.y: pic.height / 2; xScale: box.zoom; yScale: box.zoom },
                Translate { x: box.panX; y: box.panY }
            ]
            visible: !box.isVideo
            scale: box.shown ? 1 : 0.96
            Behavior on scale { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } }
        }
        Spinner { anchors.centerIn: parent; size: 22; running: box.shown && pic.status === Image.Loading }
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
        WheelHandler { // (a video's too: the wheel stays in the viewer, the chat under it doesn't scroll)
            id: wheel
            onWheel: (event) => { if (!box.isVideo) box.zoomAt(box.zoom * Math.pow(1.0015, event.angleDelta.y), wheel.point.position) }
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
            if (box.isVideo || !box.onPicture(point.position)) return
            if (box.zoom > 1) box.resetZoom()
            else box.zoomAt(2.5, view.mapFromItem(box, point.position.x, point.position.y))
        }
    }
    Timer { // the double-tap window: the fold waits it out so a double tap only zooms (as Android's does)
        id: foldTimer
        interval: Qt.styleHints.mouseDoubleClickInterval
        repeat: false
        onTriggered: box.barsVisible = !box.barsVisible
    }

    Item { // top: where it is in the set, and close
        id: topBar
        anchors.left: parent.left
        anchors.right: parent.right
        height: 52
        opacity: box.barsVisible ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Ui.fast } }
        Rectangle {
            anchors.centerIn: parent
            visible: box.count > 1
            width: counter.implicitWidth + 20
            height: 26
            radius: 13
            color: Qt.rgba(0, 0, 0, 0.5)
            Text {
                id: counter
                objectName: "lightboxCounter"
                anchors.centerIn: parent
                text: qsTr("%1 / %2").arg(box.index + 1).arg(box.count)
                color: "white" // (over the dark backdrop, whatever the theme)
                font.pixelSize: Ui.fontSmall + 1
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
            tip: qsTr("Close (Esc)")
            onClicked: box.hide()
        }
        RoundButton {
            objectName: "lightboxDownload"
            anchors.right: closeBtn.left
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            visible: !!box.current.sha
            enabled: box.barsVisible
            icon: "download"
            tip: qsTr("Download")
            onClicked: box.saveImage(box.current)
        }
    }

    RoundButton {
        id: prevBtn
        objectName: "lightboxPrev"
        anchors.left: parent.left
        anchors.leftMargin: 14
        anchors.verticalCenter: view.verticalCenter
        visible: box.count > 1
        enabled: box.barsVisible && box.index > 0
        opacity: !box.barsVisible ? 0 : (box.index > 0 ? 1 : 0.35)
        Behavior on opacity { NumberAnimation { duration: Ui.fast } }
        icon: "chevron-left"
        tip: qsTr("Previous (Left)")
        onClicked: box.prev()
    }
    RoundButton {
        id: nextBtn
        objectName: "lightboxNext"
        anchors.right: parent.right
        anchors.rightMargin: 14
        anchors.verticalCenter: view.verticalCenter
        visible: box.count > 1
        enabled: box.barsVisible && box.index < box.count - 1
        opacity: !box.barsVisible ? 0 : (box.index < box.count - 1 ? 1 : 0.35)
        Behavior on opacity { NumberAnimation { duration: Ui.fast } }
        icon: "chevron-right"
        tip: qsTr("Next (Right)")
        onClicked: box.next()
    }

    Rectangle { // bottom: the picture's name and what the agent said it shows
        id: bottomBar
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: barCol.height + 24
        color: Qt.rgba(0, 0, 0, 0.55)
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
                font.pixelSize: Ui.fontSmall + 1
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
                    font.pixelSize: Ui.fontSmall + 1
                }
            }
        }
    }

    Keys.onLeftPressed: box.isVideo && box.count === 1 && videoLoader.item ? videoLoader.item.seekBy(-5000) : box.prev()
    Keys.onRightPressed: box.isVideo && box.count === 1 && videoLoader.item ? videoLoader.item.seekBy(5000) : box.next()
    Keys.onSpacePressed: if (box.isVideo && videoLoader.item) videoLoader.item.toggle()
    Keys.onPressed: (e) => {
        if (e.key === Qt.Key_F && box.isVideo && !(e.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))) {
            box.setFullscreen(!box.fullscreen)
            e.accepted = true
        }
    }

    // a round button over the dark backdrop (white, whatever the theme)
    component RoundButton: Rectangle {
        id: rb
        property string icon: ""
        property string tip: ""
        signal clicked()
        width: 40; height: 40; radius: 20
        color: Qt.rgba(1, 1, 1, rbHover.hovered && rb.enabled ? 0.22 : 0.12)
        opacity: enabled ? 1 : 0.35
        Behavior on color { ColorAnimation { duration: Ui.fast } }
        Icon { anchors.centerIn: parent; name: rb.icon; size: 20; color: "white" }
        HoverHandler { id: rbHover; cursorShape: rb.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor }
        TapHandler { enabled: rb.enabled; gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: rb.clicked() }
        ToolTip.visible: rbHover.hovered && rb.tip !== ""
        ToolTip.text: rb.tip
        ToolTip.delay: 500
        Accessible.role: Accessible.Button
        Accessible.name: rb.tip
        Accessible.onPressAction: if (rb.enabled) rb.clicked()
    }
}
