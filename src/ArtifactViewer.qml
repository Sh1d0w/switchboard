import QtQuick
import Switchboard
import QtQuick.Controls
import QtQuick.Layouts

// The project's artifacts (in an agent's chat, the ones made there: `scoped`), large over the
// window: the list on the left, the one picked on the right (the one place an artifact shows:
// Main.qml opens this from any click that opens one,
// with that artifact picked; the dock's Artifacts pill opens it on the list). Its toggle fills
// the whole window with the artifact (fullWindow, the list hidden): the design canvas gets the
// room of a canvas. Picking another row waits while an edit or canvas notes are unsaved. It
// closes on Esc, a click outside or its close button (never while an edit is unsaved), and
// takes the open artifact with it. Search across contents and delete: the browser (Ctrl+Shift+F).
Popup {
    id: viewer
    readonly property bool artifactOpen: backend.artifact.id !== undefined
    readonly property alias panel: big
    property bool fullWindow: false
    signal browseRequested() // the search-and-delete browser
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: fullWindow ? (parent ? parent.width : 1200) : Math.min(1600, (parent ? parent.width : 1200) - 80)
    height: fullWindow ? (parent ? parent.height : 800) : (parent ? parent.height : 800) - 80
    modal: true
    focus: true // (Esc reaches it at once)
    padding: 0
    readonly property bool busy: big.editing || big.feedbackDirty
    // (Esc is the canvas's first while its comment pop-up is open or its comment tool is on)
    closePolicy: busy ? Popup.NoAutoClose : big.escTaken ? Popup.CloseOnPressOutside : Popup.CloseOnEscape | Popup.CloseOnPressOutside
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.55) }
    background: Rectangle { color: Ui.sidebar; radius: viewer.fullWindow ? 0 : Ui.radius; border.color: Ui.line }
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast } }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Ui.fast } }
    onArtifactOpenChanged: if (!artifactOpen) fullWindow = false // (deleted or closed: back to the list)
    onAboutToHide: backend.dropArtifactOpens() // (a row clicked just before doesn't bring it back)
    // The artifact a click asked for, while it comes (Main.qml opens the view at the click):
    // its row shows it's on its way, and with none shown yet the right side says so.
    property string opening: ""
    property bool openedEarly: false // the click that is on its way opened the view
    readonly property var openingRow: opening === "" ? null : (pool.find(r => r.id === opening) || backend.artifacts.find(r => r.id === opening) || null) // (an agent's own list holds ones the project's newest may not)
    Connections {
        target: backend
        function onArtifactChanged() {
            if (backend.artifact.id === viewer.opening || backend.artifact.id === undefined) {
                viewer.opening = ""
                viewer.openedEarly = false
            }
        }
        function onArtifactOpenFailed(id) {
            if (id !== viewer.opening)
                return
            viewer.opening = ""
            // (it said why, as a toast: what it opened for nothing goes again)
            if (viewer.openedEarly && !viewer.artifactOpen)
                viewer.close()
            viewer.openedEarly = false
        }
    }
    onClosed: {
        opening = ""
        openedEarly = false
        fullWindow = false // (reopening starts in the large view)
        filter.text = ""
        if (backend.artifact.id !== undefined)
            backend.closeArtifact() // (closing the view closes the artifact)
    }
    // pick a row: the artifact on the right (not while an edit or notes would be lost)
    function pick(id) {
        if (id === backend.artifact.id) return
        if (busy) { backend.toast(qsTr("Save or cancel the edit (or send the comment) first.")); return }
        backend.openArtifact(id, 0, false, true)
    }
    // In an agent's chat (any chat but the coordinator or main chat: backend.artifactScope) the
    // list is the artifacts made in that chat, read from the server by chat (the project's list
    // holds only its newest 1000); "Show all" widens it until the view closes or the chat
    // changes. Opened on an artifact made elsewhere (a link, the browser), it starts wide, so
    // the one showing is in the list.
    readonly property bool scoped: backend.artifactScope !== ""
    property bool showAll: false
    readonly property bool narrowed: scoped && !showAll
    // one open (or on its way) takes the room; until then the list does
    readonly property bool reading: artifactOpen || opening !== ""
    readonly property var pool: narrowed ? backend.chatArtifacts : backend.artifacts
    readonly property int chatCount: backend.chatArtifactsTotal
    // the artifact showing was made in another chat
    function shownElsewhere() {
        return scoped && artifactOpen && (backend.artifact.thread_id || "") !== backend.artifactScope
    }
    onAboutToShow: showAll = shownElsewhere()
    Connections {
        target: backend
        function onThreadSelected() { viewer.showAll = false }
        function onArtifactChanged() { if (viewer.visible && viewer.narrowed && viewer.shownElsewhere()) viewer.showAll = true }
    }
    readonly property string query: filter.visible || fullWindow ? filter.text.trim().toLowerCase() : "" // (the field hides at 6 or fewer)
    readonly property var rows: pool.slice().sort((a, b) => (b.updated || 0) - (a.updated || 0))
                                   .filter(a => query === "" || (a.title || "").toLowerCase().indexOf(query) >= 0)

    contentItem: RowLayout {
        spacing: 0
        // ---- the list ----
        Rectangle {
            objectName: "artifactList"
            // (with one open and nothing to list beside it, the list gives its column to the artifact)
            visible: !viewer.fullWindow && (!viewer.artifactOpen || viewer.pool.length > 0)
            Layout.preferredWidth: viewer.reading ? Math.min(320, viewer.width * 0.28) : -1
            Layout.fillWidth: !viewer.reading
            Layout.fillHeight: true
            color: "transparent"
            radius: Ui.radius
            ColumnLayout {
                anchors.fill: parent
                spacing: 0
                RowLayout {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 52
                    Layout.leftMargin: 16
                    Layout.rightMargin: 8
                    spacing: 8
                    Icon { name: "layers"; size: 16; color: Ui.muted }
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: qsTr("Artifacts")
                        color: Ui.strong
                        font.pixelSize: Ui.fontBody + 1
                        font.weight: Font.DemiBold
                    }
                    Text { textFormat: Text.PlainText; text: String(viewer.narrowed ? viewer.chatCount : backend.artifactsTotal); color: Ui.muted; font.pixelSize: Ui.fontSmall + 1 }
                    IconButton {
                        objectName: "artifactsBrowse"
                        icon: "search"; iconSize: 14
                        tip: qsTr("Search contents and delete artifacts (Ctrl+Shift+F)")
                        onClicked: viewer.browseRequested()
                    }
                    CloseButton { // (the artifact's own header has one when one shows)
                        objectName: "artifactViewerClose"
                        visible: !viewer.reading
                        onClicked: viewer.close()
                    }
                }
                // whose: this chat's (an agent's chat) or the whole project's
                Row {
                    objectName: "artifactScope"
                    visible: viewer.scoped
                    Layout.leftMargin: 16
                    Layout.rightMargin: 12
                    Layout.bottomMargin: 8
                    spacing: 6
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: viewer.narrowed ? qsTr("Made in this chat") : qsTr("All in the project")
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                    }
                    Text {
                        objectName: "artifactScopeSwitch"
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: viewer.narrowed ? qsTr("Show all (%1)").arg(backend.artifactsTotal) : qsTr("Only this chat's (%1)").arg(viewer.chatCount)
                        color: scopeArea.containsMouse ? Ui.strong : Ui.link
                        font.pixelSize: Ui.fontSmall
                        font.underline: activeFocus // (reached with Tab: Enter or Space switches)
                        activeFocusOnTab: true
                        Keys.onReturnPressed: viewer.showAll = !viewer.showAll
                        Keys.onEnterPressed: viewer.showAll = !viewer.showAll
                        Keys.onSpacePressed: viewer.showAll = !viewer.showAll
                        Behavior on color { ColorAnimation { duration: Ui.fast } }
                        MouseArea {
                            id: scopeArea
                            anchors.fill: parent
                            anchors.margins: -4 // (a little more to hit than the small words)
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: viewer.showAll = !viewer.showAll
                        }
                        Accessible.role: Accessible.Button
                        Accessible.name: text
                        Accessible.focusable: true
                        Accessible.onPressAction: viewer.showAll = !viewer.showAll
                    }
                }
                Field {
                    id: filter
                    objectName: "artifactFilter"
                    visible: viewer.pool.length > 6
                    Layout.fillWidth: true
                    Layout.leftMargin: 12
                    Layout.rightMargin: 12
                    Layout.bottomMargin: 6
                    placeholderText: qsTr("Filter by title")
                }
                Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Ui.line }
                ListView {
                    id: list
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    topMargin: 6
                    bottomMargin: 6
                    // (keyed: an artifact saved while the list shows must not remake its rows)
                    model: KeyedModel { key: "id"; rows: viewer.rows }
                    boundsBehavior: Flickable.StopAtBounds
                    delegate: Rectangle {
                        id: row
                        required property var modelData
                        objectName: "artifactRow"
                        readonly property bool on: backend.artifact.id === modelData.id
                        width: list.width - 12
                        x: 6
                        height: 52
                        radius: Math.max(Ui.smallRadius, 8)
                        color: on ? Ui.selection : rh.hovered ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.5) : "transparent"
                        Behavior on color { ColorAnimation { duration: Ui.fast } }
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 10
                            Rectangle {
                                implicitWidth: 30; implicitHeight: 30
                                radius: Math.max(Ui.smallRadius, 7)
                                color: Ui.accentSoft
                                Icon {
                                    id: rowIcon
                                    anchors.centerIn: parent
                                    readonly property bool coming: viewer.opening === row.modelData.id && !row.on
                                    name: coming ? "loader" : Ui.artifactIcon(row.modelData.kind)
                                    size: 15
                                    color: Ui.accent
                                    RotationAnimator on rotation { running: rowIcon.coming; from: 0; to: 360; duration: 900; loops: Animation.Infinite; onStopped: if (target) target.rotation = 0 }
                                }
                            }
                            Column {
                                Layout.fillWidth: true
                                spacing: 2
                                Text { width: parent.width; text: row.modelData.title; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: row.on ? Font.DemiBold : Font.Normal; elide: Text.ElideRight; textFormat: Text.PlainText }
                                Text {
                                    textFormat: Text.PlainText
                                    text: qsTr("%1 · v%2").arg(row.modelData.kind).arg(row.modelData.version)
                                    color: Ui.muted; font.pixelSize: Ui.fontSmall
                                }
                            }
                        }
                        HoverHandler { id: rh; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: viewer.pick(row.modelData.id) }
                        Accessible.role: Accessible.Button
                        Accessible.name: row.modelData.title
                        Accessible.onPressAction: viewer.pick(row.modelData.id)
                    }
                    Text {
                        anchors.centerIn: parent
                        width: parent.width - 40
                        visible: list.count === 0
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        text: viewer.pool.length > 0 ? qsTr("No artifact's title has “%1”.").arg(filter.text.trim())
                            : viewer.narrowed ? qsTr("This chat hasn't made any artifacts yet. Ask for one, e.g. “write the plan as an artifact”.")
                            : qsTr("No artifacts yet. Agents create them for plans, docs and diagrams; ask for one, e.g. “write the plan as an artifact”.")
                        color: Ui.muted
                        font.pixelSize: Ui.fontBody
                    }
                }
            }
        }
        Rectangle { visible: !viewer.fullWindow && viewer.reading; Layout.fillHeight: true; Layout.preferredWidth: 1; color: Ui.line }
        // ---- the one picked ----
        Item {
            visible: viewer.reading
            Layout.fillWidth: true
            Layout.fillHeight: true
            ArtifactPanel {
                id: big
                objectName: "bigArtifact"
                anchors.fill: parent
                fullWindow: viewer.fullWindow
                visible: viewer.visible && viewer.artifactOpen
                showing: viewer.opened && viewer.artifactOpen
                radius: Ui.radius
                onDismissRequested: viewer.close()
                onFullWindowRequested: viewer.fullWindow = !viewer.fullWindow
            }
            Column { // none picked (or the one asked for is on its way)
                anchors.centerIn: parent
                width: Math.min(parent.width - 60, 380)
                visible: !viewer.artifactOpen
                spacing: 12
                Icon {
                    id: noneIcon
                    objectName: "artifactOpening"
                    anchors.horizontalCenter: parent.horizontalCenter
                    readonly property bool coming: viewer.opening !== ""
                    name: coming ? "loader" : "layers"
                    size: 28
                    color: Ui.muted
                    RotationAnimator on rotation { running: noneIcon.coming; from: 0; to: 360; duration: 900; loops: Animation.Infinite; onStopped: if (target) target.rotation = 0 }
                }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: viewer.opening !== "" ? (viewer.openingRow && viewer.openingRow.title ? qsTr("Opening “%1”…").arg(viewer.openingRow.title) : qsTr("Opening…"))
                        : qsTr("Nothing to show yet.")
                    color: Ui.muted
                    font.pixelSize: Ui.fontBody
                }
            }
        }
    }
}
