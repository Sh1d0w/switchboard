import QtQuick
import QtQuick.Controls
import QtQuick.Effects

// The ground of what floats over the window: menus, lists that drop down, dialogs. The window's
// own content shows through it, blurred, while Ui.glass allows it; otherwise it's solid.
//   Popup { background: Glass {} }
Item {
    id: glass
    property real radius: Ui.cardCorner
    property color color: Ui.raised
    property bool floats: true // (a dialog that fills the window has no edge and no shadow)
    property bool solid: false // (a document is read on a plain ground)
    property int over: 0       // the modals open that are no reason to stay solid: the dialog itself
    // (only the page can be blurred: over another dialog it would show the page through both)
    readonly property bool blurred: Ui.glass && floats && !solid && Ui.modals <= over && page !== null
                                    && GraphicsInfo.api !== GraphicsInfo.Software && GraphicsInfo.api !== GraphicsInfo.Unknown
    readonly property Item page: ApplicationWindow.contentItem

    SoftShadow {
        visible: glass.floats
        anchors.fill: parent
        radius: glass.radius
        offsetY: 8
        blur: 28
        color: Qt.rgba(0, 0, 0, Ui.light ? 0.18 : 0.42)
    }
    Loader {
        anchors.fill: parent
        active: glass.blurred && glass.visible
        sourceComponent: Item {
            id: pane
            Connections { // (what moves the popup isn't always a property here: read once a frame)
                target: pane.Window.window
                function onAfterAnimating() {
                    const at = pane.mapToItem(glass.page, 0, 0), was = behind.sourceRect, now = Date.now()
                    const moved = at.x !== was.x || at.y !== was.y || pane.width !== was.width || pane.height !== was.height
                    const catchUp = late.drew // (this frame is the timer's own)
                    late.drew = false
                    // (blurred, what goes on behind needn't be drawn for every frame)
                    if (moved || !catchUp && now - behind.drawn >= late.interval) {
                        behind.sourceRect = Qt.rect(at.x, at.y, pane.width, pane.height)
                        behind.draw(now)
                    } else if (!catchUp && !late.running) {
                        late.start()
                    }
                    if (catchUp) pace.last = 0
                    else pace.frame(now)
                }
            }
            ShaderEffectSource {
                id: behind
                anchors.fill: parent
                visible: false
                live: false
                property real drawn: 0
                function draw(now) { drawn = now; late.stop(); scheduleUpdate() }
                sourceItem: glass.page
                textureSize: Qt.size(Math.max(1, Math.ceil(width / 2)), Math.max(1, Math.ceil(height / 2)))
            }
            Timer { // the last change, when it came too soon after a drawing (its own frame asks for no other)
                id: late
                property bool drew: false
                interval: 200
                onTriggered: { drew = true; behind.draw(Date.now()) }
            }
            Item {
                id: shape
                anchors.fill: parent
                visible: false
                layer.enabled: true
                Rectangle { anchors.fill: parent; radius: glass.radius }
            }
            MultiEffect {
                anchors.fill: parent
                source: behind
                autoPaddingEnabled: false
                blurEnabled: true
                blur: 1
                blurMax: 32
                // (what's behind keeps a third of its range, by the app's own ground: a bright picture
                // under a dark dialog would take its words with it. Ui.glassWorst is the worst of it)
                contrast: -Ui.glassFlat
                brightness: Ui.light ? Ui.glassFlat / 2 : -Ui.glassFlat / 2
                maskEnabled: true
                maskSource: shape
            }
            QtObject { // the frames of its opening, timed: a computer that can't keep up gets solid ones
                id: pace
                property real last: 0
                property var gaps: []
                function frame(now) {
                    if (last > 0 && now - last < 450 && gaps.length < 8) { // (a longer one: nothing moved)
                        gaps.push(now - last)
                        if (gaps.length === 8) Ui.glassPace(gaps.sort((a, b) => a - b)[4])
                    }
                    last = now
                }
            }
        }
    }
    Rectangle {
        anchors.fill: parent
        radius: glass.radius
        color: Qt.alpha(glass.color, glass.blurred ? Ui.glassTint : 1)
        border.width: glass.floats ? 1 : 0
        border.color: Ui.line
    }
}
