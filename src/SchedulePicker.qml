import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// When an automation runs: a preset (Once, Hourly, Daily, Weekdays, Weekly, Monthly, Cron),
// its few controls, the time zone, and a preview that is always there: the timetable in
// words and the next runs as the server works them out. load() sets it from a definition;
// changed() reports every edit as the definition's cron, once_at and tz.
ColumnLayout {
    id: sp
    spacing: 12

    readonly property bool narrow: width < 460 // (the seven presets don't fit side by side)

    // ---- what it holds ----
    property string preset: "daily"
    property int hour: 9
    property int minute: 0
    property int every: 1
    property var days: [1]
    property int dom: 1
    property string cronText: ""
    property int year: 2026
    property int month: 1 // 1-12
    property int day: 1
    property string zone: ""      // IANA id, "" = the server's own (legacy)
    property bool legacyZone: false // loaded without one: "Server time" stays on offer
    readonly property string serverZone: backend.serverTz
    readonly property string localZone: schedule.localZone()
    readonly property string effectiveZone: zone !== "" ? zone : serverZone

    // ---- what it says ----
    readonly property string cron: preset === "cron" ? cronText.trim().split(/\s+/).join(" ") : schedule.compose(state())
    readonly property real onceAt: preset === "once" ? schedule.moment(year, month, day, hour, minute, effectiveZone) : 0
    property var next: []
    property string error: ""
    property bool checking: false
    // a one-off that already ran, loaded as it is: it can still be renamed and edited; a new
    // time runs it again
    property real loadedOnce: 0
    readonly property bool spent: preset === "once" && loadedOnce > 0 && loadedOnce <= Date.now() && Math.floor(onceAt / 60000) === Math.floor(loadedOnce / 60000)
    readonly property bool valid: error === "" && !checking && (preset !== "cron" || cron !== "") && (preset !== "once" || onceAt > Date.now() || spent)
    readonly property string words: preset === "cron" && cron === "" ? qsTr("Type a cron timetable") : schedule.describe(cron, onceAt, effectiveZone)
    signal changed(string cron, real onceAt, string tz)

    readonly property var presets: [
        { key: "once", label: qsTr("Once") }, { key: "hourly", label: qsTr("Hourly") }, { key: "daily", label: qsTr("Daily") },
        { key: "weekdays", label: qsTr("Weekdays") }, { key: "weekly", label: qsTr("Weekly") },
        { key: "monthly", label: qsTr("Monthly") }, { key: "cron", label: qsTr("Cron") }
    ]
    readonly property var hourSteps: [1, 2, 3, 4, 6, 8, 12]

    function state() { return { preset: preset, minute: minute, hour: hour, every: every, days: days, dom: dom } }
    property bool loading: false
    function load(cron, onceAt, tz) {
        loading = true
        const s = schedule.parse(cron || "", onceAt || 0)
        zone = tz || ""
        legacyZone = (tz || "") === "" && (cron || "") !== ""
        preset = s.preset
        hour = s.hour; minute = s.minute; every = s.every; days = s.days; dom = s.dom
        cronText = cron || ""
        loadedOnce = onceAt || 0
        if (onceAt > 0) {
            const p = schedule.parts(onceAt, effectiveZone)
            year = p.year; month = p.month; day = p.day; hour = p.hour; minute = p.minute
        } else {
            const t = new Date(Date.now() + 86400000)
            year = t.getFullYear(); month = t.getMonth() + 1; day = t.getDate()
        }
        loading = false
        preview.restart()
    }
    function edit(fn) {
        fn()
        if (!loading) {
            changed(cron, onceAt, zone)
            preview.restart()
        }
    }
    function choose(key) {
        if (key === preset) return
        edit(() => {
            if (key === "cron" && preset !== "cron") cronText = preset === "once" ? schedule.compose({ preset: "daily", minute: minute, hour: hour }) : cron
            if (key === "once") { // the next time this clock time comes round, in the schedule's zone
                const p = schedule.parts(schedule.nextMoment(hour, minute, effectiveZone), effectiveZone)
                year = p.year; month = p.month; day = p.day
            }
            if (key === "hourly" && hourSteps.indexOf(every) < 0) every = 1
            preset = key
        })
    }

    // ---- the server's word on it (next runs, or why not) ----
    property int seq: 0
    Timer {
        id: preview
        interval: 250
        onTriggered: {
            if ((sp.preset === "cron" && sp.cron === "") || sp.spent) { sp.error = ""; sp.next = []; return }
            const s = ++sp.seq
            sp.checking = true
            const body = sp.preset === "once" ? { once_at: Math.round(sp.onceAt), tz: sp.zone } : { cron: sp.cron, tz: sp.zone }
            backend.request("POST", "/automations/preview", body, (err, r) => {
                if (s !== sp.seq) return
                sp.checking = false
                sp.error = err ? err : (r && r.error) ? r.error : ""
                sp.next = !err && r && r.next ? r.next : []
            })
        }
    }

    // ---- preset: a segmented control with a sliding highlight, or a list in a narrow form ----
    Select {
        objectName: "schedulePresets"
        visible: sp.narrow
        Layout.fillWidth: true
        Accessible.name: qsTr("How often")
        model: sp.presets.map(p => p.label)
        currentIndex: seg.current
        onActivated: (i) => sp.choose(sp.presets[i].key)
    }
    Rectangle {
        id: seg
        visible: !sp.narrow
        Layout.fillWidth: true
        implicitHeight: 34
        radius: height / 2
        color: Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.55)
        border.color: seg.activeFocus ? Ui.accent : Ui.line
        activeFocusOnTab: true
        readonly property int current: sp.presets.findIndex(p => p.key === sp.preset)
        readonly property real cell: (width - 6) / sp.presets.length
        Keys.onLeftPressed: if (current > 0) sp.choose(sp.presets[current - 1].key)
        Keys.onRightPressed: if (current < sp.presets.length - 1) sp.choose(sp.presets[current + 1].key)
        Rectangle { // the selection, sliding between segments
            x: 3 + seg.cell * Math.max(0, seg.current)
            y: 3
            width: seg.cell
            height: seg.height - 6
            radius: height / 2
            color: Ui.selection
            Behavior on x { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        }
        Row {
            x: 3
            anchors.verticalCenter: parent.verticalCenter
            Repeater {
                model: sp.presets
                Item {
                    required property var modelData
                    required property int index
                    width: seg.cell
                    height: seg.height - 6
                    Text {
                        anchors.centerIn: parent
                        width: parent.width - 4
                        horizontalAlignment: Text.AlignHCenter
                        fontSizeMode: Text.HorizontalFit // (a narrow window: "Weekdays" stays in its segment)
                        minimumPixelSize: Ui.fontSmall
                        textFormat: Text.PlainText
                        text: modelData.label
                        color: index === seg.current || segHover.hovered ? Ui.strong : Ui.text
                        font.pixelSize: Ui.fontBody
                        font.weight: index === seg.current ? Font.DemiBold : Font.Normal
                        Behavior on color { ColorAnimation { duration: Ui.fast } }
                    }
                    HoverHandler { id: segHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: { sp.choose(modelData.key); seg.forceActiveFocus() } }
                }
            }
        }
    }

    // ---- the preset's controls ----
    Item {
        Layout.fillWidth: true
        implicitHeight: controls.implicitHeight
        Behavior on implicitHeight { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        clip: true
        ColumnLayout {
            id: controls
            objectName: "scheduleControls"
            width: parent.width
            spacing: 10
            // re-appears softly when the preset changes
            opacity: 1
            Connections {
                target: sp
                function onPresetChanged() { fadeIn.restart() }
            }
            NumberAnimation { id: fadeIn; target: controls; property: "opacity"; from: 0.2; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }

            // Once: a date and a time
            RowLayout {
                visible: sp.preset === "once"
                spacing: 10
                Text { textFormat: Text.PlainText; text: qsTr("On"); color: Ui.text; font.pixelSize: Ui.fontBody }
                Rectangle {
                    id: dateBtn
                    implicitWidth: dateRow.implicitWidth + 22
                    implicitHeight: 34
                    radius: Ui.rowCorner
                    color: dateHover.hovered || cal.visible ? Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.6) : Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.55)
                    border.color: cal.visible || dateBtn.activeFocus ? Ui.accent : Ui.line
                    activeFocusOnTab: true
                    Keys.onSpacePressed: cal.open()
                    Keys.onReturnPressed: cal.open()
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                    Row {
                        id: dateRow
                        anchors.centerIn: parent
                        spacing: 7
                        Icon { anchors.verticalCenter: parent.verticalCenter; name: "calendar-clock"; size: 14; color: Ui.muted }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            textFormat: Text.PlainText
                            text: new Date(sp.year, sp.month - 1, sp.day).toLocaleDateString(Qt.locale(), "ddd d MMM yyyy")
                            color: Ui.strong
                            font.pixelSize: Ui.fontBody
                        }
                        Icon { anchors.verticalCenter: parent.verticalCenter; name: "chevron-down"; size: 14; color: Ui.muted }
                    }
                    HoverHandler { id: dateHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: cal.visible ? cal.close() : cal.open() }
                    CalendarPopup {
                        id: cal
                        y: dateBtn.height + 4
                        year: sp.year; month: sp.month; day: sp.day
                        onPicked: (y, m, d) => sp.edit(() => { sp.year = y; sp.month = m; sp.day = d })
                    }
                }
                Text { textFormat: Text.PlainText; text: qsTr("at"); color: Ui.text; font.pixelSize: Ui.fontBody }
                TimeField { hour: sp.hour; minute: sp.minute; onEdited: (h, m) => sp.edit(() => { sp.hour = h; sp.minute = m }) }
            }

            // Hourly: every N hours at minute M
            RowLayout {
                visible: sp.preset === "hourly"
                spacing: 10
                Text { textFormat: Text.PlainText; text: qsTr("Every"); color: Ui.text; font.pixelSize: Ui.fontBody }
                Select {
                    Layout.preferredWidth: 72
                    model: sp.hourSteps.map(n => String(n))
                    currentIndex: sp.hourSteps.indexOf(sp.every)
                    onActivated: (i) => sp.edit(() => sp.every = sp.hourSteps[i])
                }
                Text { textFormat: Text.PlainText; text: sp.every === 1 ? qsTr("hour, at minute") : qsTr("hours, at minute"); color: Ui.text; font.pixelSize: Ui.fontBody }
                TimeField { minutesOnly: true; hour: sp.hour; minute: sp.minute; onEdited: (h, m) => sp.edit(() => sp.minute = m) }
            }

            // Daily, Weekdays: a time
            RowLayout {
                visible: sp.preset === "daily" || sp.preset === "weekdays"
                spacing: 10
                Text {
                    textFormat: Text.PlainText
                    text: sp.preset === "weekdays" ? qsTr("Monday to Friday, at") : qsTr("Every day, at")
                    color: Ui.text; font.pixelSize: Ui.fontBody
                }
                TimeField { hour: sp.hour; minute: sp.minute; onEdited: (h, m) => sp.edit(() => { sp.hour = h; sp.minute = m }) }
            }

            // Weekly: days and a time (under them in a narrow form)
            Flow {
                visible: sp.preset === "weekly"
                Layout.fillWidth: true
                spacing: 10
                DayChips { height: 34; topPadding: 2; days: sp.days; onEdited: (d) => sp.edit(() => sp.days = d) }
                RowLayout {
                    spacing: 10
                    Text { textFormat: Text.PlainText; text: qsTr("at"); color: Ui.text; font.pixelSize: Ui.fontBody }
                    TimeField { hour: sp.hour; minute: sp.minute; onEdited: (h, m) => sp.edit(() => { sp.hour = h; sp.minute = m }) }
                }
            }

            // Monthly: a day of the month and a time
            ColumnLayout {
                visible: sp.preset === "monthly"
                Layout.fillWidth: true
                spacing: 6
                Flow {
                    Layout.fillWidth: true
                    spacing: 10
                    RowLayout {
                        spacing: 10
                        Text { textFormat: Text.PlainText; text: qsTr("On day"); color: Ui.text; font.pixelSize: Ui.fontBody }
                        Select {
                            Layout.preferredWidth: 72
                            model: Array.from({ length: 31 }, (_, i) => String(i + 1))
                            currentIndex: sp.dom - 1
                            onActivated: (i) => sp.edit(() => sp.dom = i + 1)
                        }
                        Text { textFormat: Text.PlainText; text: qsTr("of each month"); color: Ui.text; font.pixelSize: Ui.fontBody }
                    }
                    RowLayout {
                        spacing: 10
                        Text { textFormat: Text.PlainText; text: qsTr("at"); color: Ui.text; font.pixelSize: Ui.fontBody }
                        TimeField { hour: sp.hour; minute: sp.minute; onEdited: (h, m) => sp.edit(() => { sp.hour = h; sp.minute = m }) }
                    }
                }
                Text {
                    visible: sp.dom > 28
                    textFormat: Text.PlainText
                    text: sp.dom === 31 ? qsTr("Months without day 31 are skipped.") : qsTr("Months without day %1 are skipped.").arg(sp.dom)
                    color: Ui.warn
                    font.pixelSize: Ui.fontSmall
                }
            }

            // Cron: as typed
            ColumnLayout {
                visible: sp.preset === "cron"
                Layout.fillWidth: true
                spacing: 5
                Field {
                    id: cronField
                    Layout.fillWidth: true
                    font.family: Ui.mono
                    placeholderText: "0 9 * * 1-5"
                    text: sp.cronText
                    onTextEdited: sp.edit(() => sp.cronText = text)
                }
                Row { // the legend, under each field of a typical expression
                    spacing: 14
                    leftPadding: 11
                    Repeater {
                        model: [qsTr("minute"), qsTr("hour"), qsTr("day"), qsTr("month"), qsTr("weekday")]
                        Text { required property string modelData; textFormat: Text.PlainText; text: modelData; color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono }
                    }
                }
            }
        }
    }

    // ---- the time zone ----
    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Icon { name: "globe"; size: 15; color: Ui.muted }
        Text { textFormat: Text.PlainText; text: qsTr("Time zone"); color: Ui.text; font.pixelSize: Ui.fontBody }
        ZoneSelect {
            Layout.fillWidth: true
            Layout.maximumWidth: 320
            zone: sp.zone
            serverZone: sp.serverZone
            offerServer: sp.legacyZone
            onPicked: (z) => sp.edit(() => sp.zone = z)
        }
    }

    // ---- the preview: always there ----
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: pcol.implicitHeight + 20
        radius: Ui.rowCorner
        color: sp.error !== "" ? Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.08) : Ui.fill
        Behavior on color { ColorAnimation { duration: Ui.normal } }
        Behavior on implicitHeight { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
        ColumnLayout {
            id: pcol
            x: 12; y: 10
            width: parent.width - 24
            spacing: 4
            RowLayout {
                spacing: 7
                Icon { name: sp.error !== "" ? "circle-alert" : "calendar-clock"; size: 15; color: sp.error !== "" ? Ui.bad : Ui.muted }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: sp.words
                    color: Ui.strong
                    font.pixelSize: Ui.fontBody
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                Spinner { size: 12; running: sp.checking }
            }
            // the next runs, or the server's reason; cross-faded as they change
            Item {
                Layout.fillWidth: true
                implicitHeight: nextText.implicitHeight
                Text {
                    id: nextText
                    width: parent.width
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    readonly property string value: sp.error !== "" ? sp.error
                        : sp.spent ? qsTr("It already ran. Pick a new time to run it again.")
                        : sp.next.length === 0 ? (sp.preset === "cron" && sp.cron === "" ? qsTr("minute hour day month weekday, e.g. 0 9 * * 1-5") : " ")
                        : qsTr("Next: %1").arg(sp.next.map(ms => schedule.when(ms, sp.effectiveZone)).join("  ·  "))
                    color: sp.error !== "" ? Ui.bad : Ui.text
                    font.pixelSize: Ui.fontBody
                    onValueChanged: swap.restart()
                    Component.onCompleted: text = value
                    SequentialAnimation {
                        id: swap
                        NumberAnimation { target: nextText; property: "opacity"; to: 0.15; duration: Ui.fast }
                        ScriptAction { script: nextText.text = nextText.value }
                        NumberAnimation { target: nextText; property: "opacity"; to: 1; duration: Ui.normal }
                    }
                }
            }
            Text { // in another zone: when that is here
                visible: sp.error === "" && sp.next.length > 0 && sp.effectiveZone !== "" && sp.effectiveZone !== sp.localZone
                Layout.fillWidth: true
                textFormat: Text.PlainText
                elide: Text.ElideRight
                text: qsTr("%1 · your time: %2").arg(sp.effectiveZone).arg(sp.next.map(ms => schedule.when(ms, sp.localZone, true)).join(", "))
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
            }
        }
    }
}
