import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The memory view's housekeeping: a helper that merges duplicate entries, drops stale facts
// and keeps MEMORY.md short. Shows when it last ran and runs next, starts one now, and sets
// how often it runs and on which model (the project's own by default; a cheap one will do).
Rectangle {
    id: card
    property var s: ({})          // GET /projects/{id}/memory-tidy
    property bool settingsOpen: false
    property bool starting: false
    property string err: ""
    property int gen: 0
    readonly property var schedules: ["weekly", "monthly", "off"]
    readonly property bool running: !!s.running

    implicitHeight: col.implicitHeight + 24
    radius: Math.max(Ui.radius, 8)
    color: Qt.rgba(Ui.surface.r, Ui.surface.g, Ui.surface.b, 0.6)
    border.color: Ui.line

    function load() {
        if (!backend.projectId) return
        const g = ++gen
        backend.request("GET", "/projects/" + backend.projectId + "/memory-tidy", null, (e, r) => {
            if (g !== gen) return
            if (e) { err = e; return }
            s = r
            when.currentIndex = Math.max(0, schedules.indexOf(r.schedule))
        })
    }
    function save(change) {
        backend.request("PUT", "/projects/" + backend.projectId + "/memory-tidy", change, (e) => { err = e || ""; load() })
    }
    function tidyNow() {
        starting = true
        err = ""
        const pid = backend.projectId
        backend.request("POST", "/projects/" + pid + "/memory-tidy", null, (e, r) => {
            if (pid !== backend.projectId) return
            starting = false
            err = e || ""
            load()
        })
    }
    function day(ms) { return new Date(ms).toLocaleDateString(Qt.locale(), "MMM d") }
    function status() {
        if (running) return qsTr("Tidying now: open its chat")
        const parts = [({ weekly: qsTr("Weekly"), monthly: qsTr("Monthly"), off: qsTr("Only when you ask") })[s.schedule] || ""]
        if (s.last_run) parts.push(qsTr("last %1").arg(day(s.last_run)))
        if (s.next_run && s.schedule !== "off") parts.push(qsTr("next %1").arg(new Date(s.next_run).toLocaleString(Qt.locale(), "ddd MMM d, HH:mm")))
        return parts.filter(p => p).join("  ·  ")
    }

    ColumnLayout {
        id: col
        x: 12; y: 12
        width: parent.width - 24
        spacing: 10
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Rectangle {
                implicitWidth: 30; implicitHeight: 30
                radius: 15
                color: Ui.accentSoft
                Icon { anchors.centerIn: parent; name: "sparkles"; size: 15; color: Ui.accent }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 1
                Text { textFormat: Text.PlainText; text: qsTr("Housekeeping"); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: card.status()
                    color: card.running ? Ui.accent : Ui.muted
                    font.pixelSize: Ui.fontSmall
                    font.underline: card.running && runHover.hovered
                    elide: Text.ElideRight
                    HoverHandler { id: runHover; cursorShape: card.running ? Qt.PointingHandCursor : Qt.ArrowCursor }
                    TapHandler { onTapped: if (card.running) backend.selectThread(card.s.running) }
                }
            }
            IconButton {
                icon: "sliders-horizontal"
                tip: qsTr("How often, and on which model")
                active: card.settingsOpen
                onClicked: { card.settingsOpen = !card.settingsOpen; if (card.settingsOpen) backend.reloadModels() }
            }
            PrimaryButton {
                text: qsTr("Tidy memory now")
                icon: "wand-sparkles"
                quiet: true
                implicitHeight: 30
                busy: card.starting
                enabled: !card.running && !card.starting
                onClicked: card.tidyNow()
            }
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            visible: card.settingsOpen
            text: qsTr("An agent merges duplicate facts, checks them against the repositories, moves detail into notes and archives what's only history. Your rules (RULES.md) stay word for word: about one that looks outdated it asks you, and your answer is applied as you chose. Unless set to only when you ask, it also runs on its own when MEMORY.md grows past 24 KB or after 20 changes by agents (at most once a day). Every tidy can be reverted from its line in the chat.")
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
            wrapMode: Text.Wrap
        }
        GridLayout {
            visible: card.settingsOpen
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 10
            rowSpacing: 8
            Text { textFormat: Text.PlainText; text: qsTr("Runs"); color: Ui.text; font.pixelSize: Ui.fontSmall + 1 }
            Select {
                id: when
                objectName: "tidySchedule"
                Layout.fillWidth: true
                model: [qsTr("Weekly"), qsTr("Monthly"), qsTr("Only when I ask")]
                onActivated: (i) => card.save({ schedule: card.schedules[i] })
            }
            Text { textFormat: Text.PlainText; text: qsTr("Model"); color: Ui.text; font.pixelSize: Ui.fontSmall + 1 }
            Select {
                id: model
                objectName: "tidyModel"
                Layout.fillWidth: true
                readonly property string saved: card.s.model || ""
                readonly property var ids: { // (the saved one too when the list lacks it)
                    const all = [""].concat(backend.models.map(m => m.id))
                    return all.indexOf(saved) >= 0 ? all : all.concat([saved])
                }
                function sync() { currentIndex = Math.max(0, ids.indexOf(card.s.model || "")) }
                model: [backend.project && backend.project.default_model
                        ? qsTr("The project's model (%1)").arg(backend.modelLabel(backend.project.default_model))
                        : qsTr("The project's model")].concat(ids.slice(1).map(id => (backend.providers, backend.chosenModelLabel(id))))
                onModelChanged: sync() // (a new list starts at 0)
                Component.onCompleted: sync()
                Connections { target: card; function onSChanged() { model.sync() } }
                onActivated: (i) => card.save({ model: ids[i] })
            }
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            visible: card.err !== ""
            text: card.err
            color: Ui.bad
            font.pixelSize: Ui.fontSmall
            wrapMode: Text.Wrap
        }
    }
}
