import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

// Settings → Export: chats as JSON Lines (an events.jsonl per chat) in a zip, to see what a
// model did (local models above all), plus a training-ready dataset (training/train.jsonl,
// eval.jsonl and stats.json) built from the same chats. Pick a range, and optionally
// projects and models (none picked: all); the server counts what the export holds as the
// choices change.
ColumnLayout {
    id: pane
    spacing: 20
    property string preset: "7" // "1", "7", "30" (days back from now) or "custom"
    property date fromDay: new Date(Date.now() - 6 * 86400000)
    property date toDay: new Date()
    property var projects: [] // picked ids
    property var models: []
    property var preview: ({ chats: 0, events: 0, projects: [], models: [] })
    property bool loaded: false
    property string err: ""
    // the download: busy while it runs, then the file it saved
    property bool busy: false
    property real bytes: 0
    property string saved: ""

    function dayStart(d) { return new Date(d.getFullYear(), d.getMonth(), d.getDate()).getTime() }
    function range() {
        if (preset === "custom") {
            const a = dayStart(fromDay), b = dayStart(toDay)
            return { from: Math.min(a, b), to: Math.max(a, b) + 86400000 - 1 } // (whole days, either order)
        }
        const now = Date.now()
        return { from: now - parseInt(preset) * 86400000, to: now }
    }
    function query() {
        const r = range()
        let q = "from=" + Math.round(r.from) + "&to=" + Math.round(r.to)
        for (const p of projects) q += "&project=" + encodeURIComponent(p)
        for (const m of models) q += "&model=" + encodeURIComponent(m)
        return q
    }
    function load() { refresh.restart() }
    function toggle(list, id) { return list.includes(id) ? list.filter(x => x !== id) : list.concat([id]) }
    // the chips: what's active in the range, and what's picked though it isn't (it still filters)
    function offered(list, picked) { return list.concat(picked.filter(id => !list.some(x => x.id === id)).map(id => ({ id: id, chats: 0 }))) }
    function projectName(id) { return (backend.projects.find(p => p.id === id) || { name: id }).name }
    function fileName() {
        const r = range(), d = (ms) => new Date(ms).toLocaleDateString(Qt.locale("C"), "yyyyMMdd")
        return "switchboard-export-" + d(r.from) + "-" + d(r.to) + ".zip"
    }
    function size(n) { return n >= 1048576 ? (n / 1048576).toLocaleString(Qt.locale(), 'f', 1) + " MB" : Math.max(1, Math.round(n / 1024)) + " KB" }
    function exportTo(file) {
        busy = true; bytes = 0; saved = ""; err = ""
        backend.download("/export?" + query(), file, (n) => pane.bytes = n, (e, path) => {
            pane.busy = false
            if (e) pane.err = e
            else pane.saved = path
        })
    }
    onPresetChanged: load()
    onFromDayChanged: load()
    onToDayChanged: load()
    onProjectsChanged: load()
    onModelsChanged: load()

    Timer { // (one preview for a burst of changes)
        id: refresh
        interval: 250
        onTriggered: backend.request("GET", "/export/preview?" + pane.query(), null, (e, r) => {
            pane.err = e || ""
            if (!e) // (each field defaulted: a reply without one, from an older server, would break the bindings)
                pane.preview = { chats: Number((r || {}).chats) || 0, events: Number((r || {}).events) || 0,
                                 projects: (r || {}).projects || [], models: (r || {}).models || [] }
            pane.loaded = true
        })
    }

    FileDialog {
        id: saveDialog
        title: qsTr("Export chats")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("Zip archives (*.zip)")]
        defaultSuffix: "zip"
        currentFolder: StandardPaths.writableLocation(StandardPaths.DownloadLocation)
        onAccepted: pane.exportTo(selectedFile.toString())
    }

    // ---- range ----
    SettingsSection {
        title: qsTr("Range")
        description: qsTr("Chats active in this time: made before its end, and active after its start.")
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Segmented {
                objectName: "exportRange"
                Layout.preferredWidth: 340
                options: [{ key: "1", label: qsTr("24 hours") }, { key: "7", label: qsTr("7 days") },
                          { key: "30", label: qsTr("30 days") }, { key: "custom", label: qsTr("Custom") }]
                current: pane.preset
                onPicked: (k) => pane.preset = k
            }
            Item { Layout.fillWidth: true }
        }
        RowLayout {
            visible: pane.preset === "custom"
            spacing: 10
            Text { textFormat: Text.PlainText; text: qsTr("From"); color: Ui.text; font.pixelSize: Ui.fontBody }
            DateButton { objectName: "exportFrom"; day: pane.fromDay; onPicked: (d) => pane.fromDay = d }
            Text { textFormat: Text.PlainText; text: qsTr("to"); color: Ui.text; font.pixelSize: Ui.fontBody }
            DateButton { objectName: "exportTo"; day: pane.toDay; onPicked: (d) => pane.toDay = d }
        }
    }

    // ---- filters ----
    SettingsSection {
        title: qsTr("Projects")
        description: pane.projects.length ? qsTr("Only chats in the projects picked.") : qsTr("All projects. Pick some to export only theirs.")
        Flow {
            Layout.fillWidth: true
            spacing: 6
            Repeater {
                model: pane.offered(pane.preview.projects, pane.projects)
                Chip {
                    required property var modelData
                    readonly property bool on: pane.projects.includes(modelData.id)
                    implicitHeight: 26
                    clickable: true
                    filled: on
                    tint: on ? Ui.accentInk : Ui.muted
                    ink: on ? Ui.strong : Ui.text
                    icon: on ? "check" : ""
                    text: pane.projectName(modelData.id) + "  " + modelData.chats
                    tip: qsTr("%n chat(s) in the range", "", modelData.chats)
                    onClicked: pane.projects = pane.toggle(pane.projects, modelData.id)
                }
            }
            Text {
                visible: pane.loaded && pane.preview.projects.length === 0 && pane.projects.length === 0
                textFormat: Text.PlainText
                text: qsTr("No chats in this range.")
                color: Ui.muted; font.pixelSize: Ui.fontBody
            }
        }
    }
    SettingsSection {
        title: qsTr("Models")
        description: pane.models.length ? qsTr("Only chats that used a model picked, at any point.") : qsTr("All models. Pick some to export only the chats that used them.")
        Flow {
            Layout.fillWidth: true
            spacing: 6
            Repeater {
                model: pane.offered(pane.preview.models, pane.models)
                Chip {
                    required property var modelData
                    readonly property bool on: pane.models.includes(modelData.id)
                    implicitHeight: 26
                    clickable: true
                    filled: on
                    tint: on ? Ui.accentInk : Ui.muted
                    ink: on ? Ui.strong : Ui.text
                    icon: on ? "check" : ""
                    text: (backend.models, backend.providers, backend.modelLabel(modelData.id)) + "  " + modelData.chats
                    tip: modelData.id
                    onClicked: pane.models = pane.toggle(pane.models, modelData.id)
                }
            }
            Text {
                visible: pane.loaded && pane.preview.models.length === 0 && pane.models.length === 0
                textFormat: Text.PlainText
                text: qsTr("No chats in this range.")
                color: Ui.muted; font.pixelSize: Ui.fontBody
            }
        }
    }

    // ---- what it holds, and the way out ----
    SettingsCard {
        padding: 16
        spacing: 12
        RowLayout {
            Layout.fillWidth: true
            spacing: 14
            IconTile { icon: "file-text" }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    objectName: "exportSummary"
                    textFormat: Text.PlainText
                    text: !pane.loaded ? qsTr("Counting…") : pane.preview.chats === 0 ? qsTr("Nothing to export")
                        : qsTr("%n chat(s)", "", pane.preview.chats) + " · " + qsTr("%n event(s)", "", pane.preview.events)
                    color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.DemiBold
                }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: backend.exportTrainingSupported
                        ? qsTr("A zip with an events.jsonl per chat (one JSON object per line: every event, with reasoning, tool calls, model changes, errors, compactions and usage), a manifest, and a training dataset (training/train.jsonl, eval.jsonl and stats.json: single-turn user → assistant examples, ready for fine-tuning).")
                        : qsTr("A zip with an events.jsonl per chat (one JSON object per line: every event, with reasoning, tool calls, model changes, errors, compactions and usage) and a manifest.")
                    color: Ui.muted; font.pixelSize: Ui.fontBody; wrapMode: Text.Wrap
                }
            }
            PrimaryButton {
                visible: !pane.busy
                objectName: "exportButton"
                text: qsTr("Export…")
                icon: "download"
                enabled: pane.loaded && pane.preview.chats > 0
                onClicked: { saveDialog.selectedFile = saveDialog.currentFolder + "/" + pane.fileName(); saveDialog.open() }
            }
            RowLayout {
                visible: pane.busy
                spacing: 8
                Spinner { size: 14; running: pane.busy }
                Text { textFormat: Text.PlainText; text: pane.bytes > 0 ? qsTr("Saving… %1").arg(pane.size(pane.bytes)) : qsTr("Saving…"); color: Ui.text; font.pixelSize: Ui.fontBody }
                PrimaryButton { quiet: true; flat: true; implicitHeight: 28; text: qsTr("Cancel"); onClicked: backend.cancelDownload() }
            }
        }
        RowLayout { // the file it saved
            visible: pane.saved !== "" && !pane.busy
            Layout.fillWidth: true
            spacing: 8
            Icon { name: "check"; size: 14; color: Ui.ok }
            Text {
                objectName: "exportSaved"
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: qsTr("Saved %1").arg(pane.saved)
                color: Ui.text; font.pixelSize: Ui.fontBody; elide: Text.ElideMiddle
            }
            PrimaryButton { quiet: true; implicitHeight: 28; text: qsTr("Show in folder"); icon: "folder"; onClicked: backend.showInFolder(pane.saved) }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 6
        Icon { name: "info"; size: 13; color: Ui.muted }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: backend.exportTrainingSupported
                ? qsTr("Secret values were masked when the chats were recorded; nothing else is removed from the events.jsonl files. The training dataset is redacted further (secrets, home paths and internal ids in the text). Check the export before you share it.")
                : qsTr("Secret values were masked when the chats were recorded; nothing else is removed. Check the export before you share it.")
            color: Ui.muted; font.pixelSize: Ui.fontBody; wrapMode: Text.Wrap
        }
    }

    ErrorBanner { text: pane.err; onDismissed: pane.err = "" }

    // a day to pick, on a calendar that goes back in time
    component DateButton: Rectangle {
        id: btn
        property date day: new Date()
        signal picked(date d)
        implicitWidth: row.implicitWidth + 22
        implicitHeight: 34
        radius: height / 2
        color: hov.hovered || cal.visible ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.6) : Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.55)
        border.color: cal.visible || btn.activeFocus ? Ui.accent : Ui.line
        activeFocusOnTab: true
        Keys.onSpacePressed: cal.open()
        Keys.onReturnPressed: cal.open()
        Behavior on color { ColorAnimation { duration: Ui.fast } }
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 7
            Icon { anchors.verticalCenter: parent.verticalCenter; name: "calendar-clock"; size: 14; color: Ui.muted }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: btn.day.toLocaleDateString(Qt.locale(), "ddd d MMM yyyy")
                color: Ui.strong
                font.pixelSize: Ui.fontBody
            }
            Icon { anchors.verticalCenter: parent.verticalCenter; name: "chevron-down"; size: 14; color: Ui.muted }
        }
        HoverHandler { id: hov; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: cal.visible ? cal.close() : cal.open() }
        CalendarPopup {
            id: cal
            objectName: "calendar"
            allowPast: true
            y: btn.height + 4
            year: btn.day.getFullYear(); month: btn.day.getMonth() + 1; day: btn.day.getDate()
            onPicked: (y, m, d) => btn.picked(new Date(y, m - 1, d))
        }
    }
}
