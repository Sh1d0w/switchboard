import QtQuick

// A chat's start, step by step, under the transcript: shown once a start takes a while (its
// machine downloading the base image, or building the project's image), so a slow start
// reads as progress, not as a chat that hangs. The steps come from the server (start_phase).
Item {
    id: sp
    property var start: null          // the thread's "start" (null: none under way)
    property bool starting: false     // the chat's status is "starting"
    property real columnWidth: 760
    property bool animated: true
    readonly property string phase: start ? (start.phase || "") : ""
    readonly property bool remote: !!(start && start.remote)
    readonly property string machine: start && start.machine ? start.machine : ""
    // A start that's quick shows as the working dots only; the card comes when it lasts, or
    // when a step that takes minutes begins.
    readonly property bool slowStep: !!start && ((phase === "image" && !!start.built) || phase === "sending" || phase === "pulling" || phase === "building" || phase === "machine" || copying)
    // the workspace step on a machine while it copies the project's repositories (its first
    // chat of the project there: they come over whole)
    readonly property bool copying: !!start && phase === "workspace" && (start.total || 0) > 0
    readonly property bool shown: starting && !!start && phase !== "" && (slowStep || serverNow - (start.began || serverNow) > 4000)
    property real now: Date.now()
    // the server's clock (its times are by it): this one's, plus how far apart they were (backend.cpp)
    readonly property real serverNow: now + (start && start.offset ? start.offset : 0)
    // what each finished step took (ms) and whether this start built the image: the server's
    readonly property var took: start && start.took ? start.took : ({})
    readonly property bool imageBuilt: !!(start && start.image_built)

    height: shown ? card.height + 16 : 0
    opacity: shown ? 1 : 0
    visible: height > 0
    clip: true
    Behavior on height { enabled: sp.animated; NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
    Behavior on opacity { enabled: sp.animated; NumberAnimation { duration: Ui.normal } }

    onStartChanged: now = Date.now()
    Timer {
        interval: 1000; repeat: true; running: sp.starting && sp.phase !== ""
        onTriggered: sp.now = Date.now()
    }

    readonly property var steps: {
        const took = (start && start.took) || {}
        // on a machine: the base image downloaded, then the project's image built on it, each
        // only when the machine lacks it (switchboard-core: internal/core/startphase.go); the
        // base is sent to the registry only once a Switchboard version
        const sent = phase === "sending" || took.sending !== undefined
        const s = !remote ? ["image", "repos", "workspace", "agent"]
                : (sent ? ["image", "sending"] : ["image"]).concat(["repos", "pulling", "building", "workspace", "agent"])
        // (waiting for its machine: a step only for the start that waited)
        return phase === "machine" || took.machine !== undefined ? ["machine"].concat(s) : s
    }
    function title(step) {
        const m = sp.machine || qsTr("the machine")
        switch (step) {
        case "machine": return sp.machine ? qsTr("Waiting for %1 to come online").arg(sp.machine) : qsTr("Waiting for a machine to come online")
        case "image": return sp.phase === "image" && sp.start && sp.start.built ? qsTr("Building the project's image")
                           : sp.imageBuilt ? qsTr("Built the project's image") : qsTr("Project image")
        case "sending": return qsTr("Sending the image to %1").arg(m)
        case "repos": return qsTr("Fetching the repositories")
        case "pulling": return qsTr("Downloading the image")
        case "building": return qsTr("Building the image on %1").arg(m)
        case "workspace": return step === sp.phase && sp.copying ? qsTr("Copying the repositories to %1").arg(m) : qsTr("Preparing the workspace")
        case "agent": return qsTr("Starting the agent")
        }
        return step
    }
    function detail(step, state) {
        if (state === "now" && sp.start) {
            const t = Ui.clock(sp.serverNow - (sp.start.since || sp.serverNow))
            if (step === "pulling" && sp.start.total > 0)
                return qsTr("%1 of %2 layers · %3").arg(sp.start.done || 0).arg(sp.start.total).arg(t)
            if (step === "workspace" && sp.copying)
                return qsTr("%1 of %2 repositories · %3 · %4").arg(sp.start.done || 0).arg(sp.start.total).arg(Ui.fileSize(sp.start.bytes || 0)).arg(t)
            return t
        }
        if (state === "done" && sp.took[step] !== undefined && sp.took[step] >= 1000)
            return Ui.clock(sp.took[step])
        return ""
    }
    function note() {
        if (!sp.start)
            return ""
        if (phase === "image" && sp.start.built)
            return qsTr("The project's image changed (a Switchboard update or a new bootstrap script), so it is built again. This happens once; later starts reuse it.")
        if (phase === "building")
            return qsTr("%1 builds the project's image (it changed: a Switchboard update, a new bootstrap script or a build secret). This happens once; later starts reuse it.").arg(sp.machine || qsTr("The machine"))
        if (phase === "sending" || phase === "pulling")
            return qsTr("%1 gets the new image once; its later starts reuse it.").arg(sp.machine || qsTr("The machine"))
        if (sp.copying)
            return qsTr("%1 gets the project's repositories once; its later starts fetch only what's new.").arg(sp.machine || qsTr("The machine"))
        if (phase === "machine")
            return sp.machine ? qsTr("%1 is offline. The chat starts as soon as it is back.").arg(sp.machine)
                              : qsTr("No machine that can run this chat is online. It starts as soon as one is.")
        return ""
    }

    Rectangle {
        id: card
        x: (sp.width - width) / 2
        y: 4
        width: Math.min(sp.columnWidth, sp.width - 48)
        height: col.implicitHeight + 28
        radius: Ui.cardCorner
        color: Ui.surface
        border.color: Ui.line
        Column {
            id: col
            x: 18; y: 14
            width: card.width - 36
            spacing: 10
            Item { // header: where, and for how long
                width: parent.width
                height: 20
                Row {
                    spacing: 10
                    anchors.verticalCenter: parent.verticalCenter
                    Spinner { size: 14; running: sp.shown; anchors.verticalCenter: parent.verticalCenter }
                    Text {
                        textFormat: Text.PlainText
                        text: sp.machine ? qsTr("Starting on %1").arg(sp.machine) : qsTr("Starting")
                        color: Ui.strong
                        font.pixelSize: Ui.fontBody
                        font.weight: Font.DemiBold
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
                Text {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: sp.start ? Ui.clock(sp.serverNow - (sp.start.began || sp.serverNow)) : ""
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                    font.family: Ui.mono
                }
            }
            Text {
                width: parent.width
                visible: text !== ""
                textFormat: Text.PlainText
                text: sp.note()
                color: Ui.muted
                font.pixelSize: Ui.fontBody
                wrapMode: Text.Wrap
                lineHeight: 1.15
            }
            Column {
                width: parent.width
                spacing: 2
                Repeater {
                    model: sp.steps
                    delegate: Item {
                        id: row
                        required property string modelData
                        required property int index
                        readonly property int at: sp.steps.indexOf(sp.phase)
                        readonly property string st: index < at ? "done" : index === at ? "now" : "next"
                        width: parent.width
                        height: 26
                        Item {
                            id: mark
                            width: 16; height: 16
                            anchors.verticalCenter: parent.verticalCenter
                            Spinner { anchors.centerIn: parent; size: 13; running: row.st === "now" && sp.shown }
                            Icon {
                                anchors.centerIn: parent
                                visible: row.st !== "now"
                                name: row.st === "done" ? "circle-check" : "circle"
                                size: 14
                                color: row.st === "done" ? Ui.ok : Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.5)
                            }
                        }
                        Text {
                            anchors.left: mark.right
                            anchors.leftMargin: 10
                            anchors.right: info.left
                            anchors.rightMargin: 12
                            anchors.verticalCenter: parent.verticalCenter
                            textFormat: Text.PlainText
                            text: sp.title(row.modelData)
                            elide: Text.ElideRight
                            color: row.st === "now" ? Ui.text : row.st === "done" ? Ui.muted : Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.6)
                            font.pixelSize: Ui.fontBody
                            font.weight: row.st === "now" ? Font.Medium : Font.Normal
                        }
                        Text {
                            id: info
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            textFormat: Text.PlainText
                            text: sp.detail(row.modelData, row.st)
                            color: row.st === "now" ? Ui.text : Ui.muted
                            font.pixelSize: Ui.fontSmall
                            font.family: Ui.mono
                        }
                    }
                }
            }
            Rectangle { // the download, as a bar (layers: a rough share of the bytes)
                visible: sp.phase === "pulling" && !!sp.start && sp.start.total > 0
                width: parent.width
                height: 4
                radius: height / 2
                color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.18)
                Rectangle {
                    height: parent.height
                    radius: height / 2
                    color: Ui.accent
                    width: sp.phase === "pulling" && !!sp.start && sp.start.total > 0 ? parent.width * Math.min(1, (sp.start.done || 0) / sp.start.total) : 0
                    Behavior on width { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                }
            }
        }
    }
}
