import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Settings → Web search: how agents search the web (switchboard_web_search). Off, the
// built-in SearXNG the server runs for itself, or the user's own instance. Only the query
// leaves the server; agents open pages with webfetch, under their project's network policy.
ColumnLayout {
    id: pane
    objectName: "webSearchPane"
    spacing: 28
    property alias testText: testQuery.text
    property var st: ({})          // GET /websearch
    property string mode: "builtin" // the mode picked here (custom is saved with its fields)
    property string err: ""
    property bool saving: false
    property bool acting: false     // restart or update under way
    property string authKind: "none"
    property bool searching: false
    property var found: null        // the test search's answer
    readonly property bool builtin: mode === "builtin"
    readonly property bool custom: mode === "custom"
    readonly property bool busyState: st.state === "starting" || acting

    property bool loading: false
    // load: the status and the saved settings into the form (on opening); refresh: only the
    // status (polling never touches what's being typed)
    function load() { fetch(true) }
    function refresh() { fetch(false) }
    function fetch(fill) {
        if (loading && !fill) return
        loading = true
        backend.request("GET", "/websearch", null, (e, r) => {
            pane.loading = false
            if (e) { pane.err = e; return }
            pane.st = r || {}
            if (fill) pane.fill()
        })
    }
    function fill() {
        mode = st.mode || "builtin"
        authKind = st.auth_kind || "none"
        url.text = st.url || ""
        authUser.text = st.auth_user || ""
        proxy.text = st.proxy || ""
        secret.text = ""
    }
    function save(m) {
        saving = true
        err = ""
        // only the custom form sends what's typed; the other modes keep the saved sign-in
        const body = m === "custom"
            ? { mode: m, url: url.text.trim(), auth_kind: authKind, auth_user: authUser.text.trim(), auth_secret: secret.text, proxy: st.proxy || "" }
            : { mode: m, url: st.url || "", auth_kind: st.auth_kind || "none", auth_user: st.auth_user || "", auth_secret: "",
                proxy: m === "builtin" ? proxy.text.trim() : (st.proxy || "") }
        backend.request("PUT", "/websearch", body, (e, r) => {
            pane.saving = false
            if (e) { pane.err = e; if (m !== "custom") pane.mode = pane.st.mode || "builtin"; return }
            pane.st = r
            pane.fill()
            backend.toast(m === "off" ? qsTr("Web search is off") : m === "custom" ? qsTr("Agents search with your SearXNG") : qsTr("Agents search with the built-in SearXNG"))
        })
    }
    function pick(m) {
        mode = m
        err = ""
        if (m !== "custom") save(m) // custom waits for its address
    }
    function restart(update) {
        acting = true
        err = ""
        backend.request("POST", "/websearch/restart", { update: update }, (e, r) => {
            pane.acting = false
            if (e) { pane.err = e; pane.refresh(); return }
            pane.st = r
            backend.toast(update ? qsTr("SearXNG %1 is running").arg(r.pinned_version || "") : qsTr("SearXNG restarted"))
        })
    }
    function search() {
        const q = testQuery.text.trim()
        if (!q || searching) return
        searching = true
        found = null
        err = ""
        backend.request("POST", "/websearch/test", { query: q, category: ["general", "it", "science", "news"][testCat.currentIndex], limit: 6 }, (e, r) => {
            pane.searching = false
            if (e) { pane.err = e } else { pane.found = r }
            pane.refresh() // a first search starts the instance
        })
    }
    // what the instance is doing, in a few words, and the line under them
    function stateTitle() {
        switch (st.state) {
        case "running": return st.healthy ? qsTr("Running") : qsTr("Running, not answering yet")
        case "starting": return qsTr("Starting…")
        case "not_started": return qsTr("Not started yet")
        case "stopped": return qsTr("Stopped")
        case "unhealthy": return qsTr("Not answering")
        case "error": return qsTr("Couldn't start")
        case "external": return st.healthy ? qsTr("Reachable") : qsTr("Not reachable")
        default: return qsTr("Checking…")
        }
    }
    function stateNote() {
        const when = st.state === "not_started" ? qsTr("Starts with the first search")
                   : st.state === "stopped" ? qsTr("Starts again with the next search") : ""
        const what = builtin
            ? [st.version ? qsTr("SearXNG %1").arg(st.version) : st.pinned_version ? qsTr("SearXNG %1 (pinned)").arg(st.pinned_version) : "", st.container || ""]
            : [st.url || "", st.version ? qsTr("SearXNG %1").arg(st.version) : ""]
        return [when].concat(what).filter(s => s).join(" · ")
    }
    // the built-in container runs an older image than the pinned one
    readonly property bool outdated: builtin && st.up_to_date === false && (!!st.container || st.state === "stopped")
    readonly property color lampTint: busyState ? Ui.accent
                                     : (st.state === "running" || st.state === "external") && st.healthy ? Ui.ok
                                     : !st.state || st.state === "not_started" || st.state === "stopped" ? Ui.muted
                                     : Ui.bad

    // poll while it starts (a first start downloads the image)
    Timer {
        interval: 2000
        repeat: true
        running: pane.visible && (pane.st.state === "starting" || pane.searching)
        onTriggered: pane.refresh()
    }
    onVisibleChanged: if (visible) load()

    // ---- the mode ----
    SettingsSection {
        title: qsTr("Search with")
        description: qsTr("Results reach agents marked as untrusted. Projects with no network don't get web search.")
        hint: qsTr("Agents search, then read what they find with webfetch. Only the search words leave this server: pages are opened under each project's network policy.")
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Repeater {
                model: [
                    { id: "off", icon: "power", name: qsTr("Off"), hint: qsTr("No web search for any agent.") },
                    { id: "builtin", icon: "server", name: qsTr("Built-in SearXNG"), hint: qsTr("Recommended. Runs on this server, reachable only by it.") },
                    { id: "custom", icon: "globe", name: qsTr("My own SearXNG"), hint: qsTr("An instance you run, with JSON results on.") }
                ]
                Rectangle {
                    id: card
                    required property var modelData
                    readonly property bool on: pane.mode === modelData.id
                    Layout.fillWidth: true
                    Layout.fillHeight: true // the three as tall as the tallest
                    Layout.preferredWidth: 1 // equal widths
                    implicitHeight: cardCol.implicitHeight + 28
                    radius: Math.max(Ui.radius, 10)
                    color: on ? Ui.accentSoft : cardHover.hovered ? Qt.tint(Ui.surface, Qt.rgba(Ui.selection.r, Ui.selection.g, Ui.selection.b, 0.6)) : Ui.surface
                    border.color: on ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.6) : Ui.line
                    Behavior on color { ColorAnimation { duration: Ui.normal } }
                    Behavior on border.color { ColorAnimation { duration: Ui.normal } }
                    scale: cardTap.pressed ? 0.98 : 1
                    Behavior on scale { NumberAnimation { duration: Ui.fast; easing.type: Easing.OutCubic } }
                    ColumnLayout {
                        id: cardCol
                        x: 14; y: 14
                        width: parent.width - 28
                        spacing: 10
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            IconTile { size: 30; icon: card.modelData.icon; tint: card.on ? Ui.accent : Ui.muted }
                            Item { Layout.fillWidth: true }
                            Rectangle { // the pick
                                implicitWidth: 18; implicitHeight: 18; radius: 9
                                color: card.on ? Ui.accent : "transparent"
                                border.width: card.on ? 0 : 1.5
                                border.color: Ui.line
                                Behavior on color { ColorAnimation { duration: Ui.normal } }
                                Icon {
                                    anchors.centerIn: parent
                                    name: "check"; size: 12; color: Ui.accentText
                                    opacity: card.on ? 1 : 0
                                    scale: card.on ? 1 : 0.5
                                    Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                                    Behavior on scale { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutBack } }
                                }
                            }
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: card.modelData.name
                            color: card.on ? Ui.accent : Ui.strong
                            font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            Layout.topMargin: -6
                            text: card.modelData.hint
                            color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
                        }
                    }
                    HoverHandler { id: cardHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { id: cardTap; enabled: !pane.saving; onTapped: if (!card.on || card.modelData.id === "custom") pane.pick(card.modelData.id) }
                    KeyPress { inset: false; corner: card.radius; enabled: !pane.saving; onPressed: if (!card.on || card.modelData.id === "custom") pane.pick(card.modelData.id) }
                }
            }
        }
    }

    // ---- your own instance ----
    SettingsSection {
        visible: pane.custom
        title: qsTr("Your instance")
        description: qsTr("It needs JSON results on (search: formats: [html, json] in its settings.yml).")
        SettingsCard {
            spacing: 6
            FieldLabel { text: qsTr("Address"); topPadding: 0 }
            Field { id: url; Layout.fillWidth: true; placeholderText: qsTr("https://search.example.org"); onAccepted: if (saveCustom.enabled) pane.save("custom") }
            FieldLabel { text: qsTr("Sign-in"); topPadding: 6 }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Select {
                    id: authSel
                    Layout.preferredWidth: 170
                    model: [qsTr("None"), qsTr("Basic (user, password)"), qsTr("Header token")]
                    readonly property var kinds: ["none", "basic", "header"]
                    currentIndex: Math.max(0, kinds.indexOf(pane.authKind))
                    onActivated: (i) => pane.authKind = kinds[i]
                }
                Field {
                    id: authUser
                    visible: pane.authKind !== "none"
                    Layout.preferredWidth: 150
                    placeholderText: pane.authKind === "basic" ? qsTr("User name") : qsTr("Header, e.g. X-Api-Key")
                }
                Field {
                    id: secret
                    visible: pane.authKind !== "none"
                    Layout.fillWidth: true
                    echoMode: TextInput.Password
                    placeholderText: pane.st.has_secret ? qsTr("Saved: type to replace") : pane.authKind === "basic" ? qsTr("Password") : qsTr("Token")
                }
                Item { visible: pane.authKind === "none"; Layout.fillWidth: true }
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 6
                spacing: 8
                Icon { name: "lock"; size: 13; color: Ui.muted }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: qsTr("The password or token is kept encrypted on the server and never shown again.")
                    color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
                }
                PrimaryButton {
                    id: saveCustom
                    text: qsTr("Save")
                    icon: "check"
                    busy: pane.saving
                    enabled: /^https?:\/\/\S+$/.test(url.text.trim()) && (pane.authKind === "none" || authUser.text.trim() !== "")
                    onClicked: pane.save("custom")
                }
            }
        }
    }

    // ---- status ----
    SettingsSection {
        visible: pane.mode !== "off" && (pane.builtin || pane.st.mode === "custom")
        title: qsTr("Status")
        SettingsCard {
            padding: 0
            spacing: 0
            SettingsListRow {
                title: pane.acting ? qsTr("Restarting…") : pane.stateTitle()
                subtitle: pane.stateNote()
                leadingWidth: 34
                leading: Item { // the light; it pulses while starting
                    width: 34; height: 34
                    Rectangle {
                        anchors.centerIn: parent
                        width: 34; height: 34; radius: Math.round(34 * 0.28)
                        color: Qt.rgba(pane.lampTint.r, pane.lampTint.g, pane.lampTint.b, 0.12)
                        Behavior on color { ColorAnimation { duration: Ui.normal } }
                    }
                    Rectangle {
                        anchors.centerIn: parent
                        width: 10; height: 10; radius: 5
                        color: pane.lampTint
                        opacity: 0
                        visible: pane.busyState
                        SequentialAnimation on scale { running: pane.busyState; loops: Animation.Infinite; NumberAnimation { from: 1; to: 2.2; duration: 1100; easing.type: Easing.OutCubic } PauseAnimation { duration: 300 } }
                        SequentialAnimation on opacity { running: pane.busyState; loops: Animation.Infinite; NumberAnimation { from: 0.45; to: 0; duration: 1100; easing.type: Easing.OutCubic } PauseAnimation { duration: 300 } }
                    }
                    Rectangle { anchors.centerIn: parent; width: 9; height: 9; radius: 4.5; color: pane.lampTint; Behavior on color { ColorAnimation { duration: Ui.normal } } }
                }
                badges: [
                    Chip { // only a running container can be behind its pinned version
                        visible: pane.builtin && !!pane.st.container && !pane.st.up_to_date
                        icon: "download"
                        text: qsTr("update available")
                        tint: Ui.warn
                    }
                ]
                actionsWidth: pane.outdated ? 150 : 40
                actions: [
                    PrimaryButton {
                        visible: pane.outdated
                        quiet: true
                        implicitHeight: 28
                        icon: "download"
                        text: qsTr("Update")
                        busy: pane.acting
                        enabled: !pane.busyState
                        ToolTip.visible: hovered
                        ToolTip.delay: 400
                        ToolTip.text: qsTr("Restart it on the pinned version (%1)").arg(pane.st.pinned_version || "")
                        onClicked: pane.restart(true)
                    },
                    IconButton {
                        icon: "rotate-ccw"
                        tip: pane.builtin ? qsTr("Restart (and apply changed settings)") : qsTr("Check again")
                        enabled: !pane.busyState
                        opacity: enabled ? 1 : 0.4
                        onClicked: pane.builtin ? pane.restart(false) : pane.refresh()
                    }
                ]

                RowLayout { // the last error
                    Layout.fillWidth: true
                    Layout.leftMargin: 48
                    visible: !!pane.st.last_error
                    spacing: 6
                    Icon { name: "triangle-alert"; size: 14; color: Ui.bad; Layout.alignment: Qt.AlignTop }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: (pane.st.last_error || "") + (pane.st.last_error_at ? "  ·  " + new Date(pane.st.last_error_at).toLocaleTimeString(Qt.locale(), Locale.ShortFormat) : "")
                        color: Ui.bad; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
                    }
                }
                Flow { // the engines it searches
                    Layout.fillWidth: true
                    Layout.leftMargin: 48
                    visible: (pane.st.engines || []).length > 0
                    spacing: 4
                    Repeater {
                        model: pane.st.engines || []
                        Chip { required property string modelData; text: modelData }
                    }
                }
            }
            RowLayout { // how it's kept to itself
                visible: pane.builtin
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                Layout.bottomMargin: 12
                spacing: 6
                Icon { name: "shield-check"; size: 13; color: Ui.muted }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: qsTr("Private: no port is published. At most 512 MB of memory and one CPU.")
                    color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1
                    elide: Text.ElideRight
                }
                InfoTip { text: qsTr("The server reaches it over a private socket. It uses Docker's default network.") }
            }
        }
    }

    // ---- built-in: a proxy for engine requests ----
    SettingsSection {
        visible: pane.builtin
        title: qsTr("Proxy")
        description: qsTr("Optional: send the search engines' requests through a proxy, such as Tor.")
        SettingsCard {
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Field { id: proxy; Layout.fillWidth: true; placeholderText: qsTr("e.g. socks5h://127.0.0.1:9050; several separated by commas") }
                PrimaryButton {
                    quiet: true
                    text: qsTr("Save")
                    busy: pane.saving
                    enabled: proxy.text.trim() !== (pane.st.proxy || "")
                    onClicked: pane.save("builtin")
                }
            }
        }
    }

    // ---- a test search ----
    SettingsSection {
        visible: pane.mode !== "off"
        title: qsTr("Try it")
        description: qsTr("A search as agents make it. The first one starts the built-in instance.")
        SettingsCard {
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Field {
                    id: testQuery
                    Layout.fillWidth: true
                    placeholderText: qsTr("e.g. golang context cancellation")
                    onAccepted: pane.search()
                    leftPadding: 32
                    Icon { name: "search"; size: 14; color: Ui.muted; x: 11; anchors.verticalCenter: parent.verticalCenter }
                }
                Select {
                    id: testCat
                    Layout.preferredWidth: 120
                    model: [qsTr("General"), qsTr("Code"), qsTr("Science"), qsTr("News")]
                }
                PrimaryButton {
                    text: qsTr("Search")
                    icon: "search"
                    busy: pane.searching
                    enabled: testQuery.text.trim() !== "" && !pane.searching
                    onClicked: pane.search()
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: pane.found !== null
                text: pane.found ? qsTr("%n result(s) in %1 s", "", (pane.found.results || []).length).arg(((pane.found.took_ms || 0) / 1000).toLocaleString(Qt.locale(), 'f', 1))
                                   + ((pane.found.unresponsive || []).length ? "  ·  " + qsTr("didn't answer: %1").arg(pane.found.unresponsive.join(", ")) : "") : ""
                color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
            }
            Repeater {
                model: pane.found ? pane.found.results : []
                Rectangle {
                    id: hit
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true
                    implicitHeight: hitCol.implicitHeight + 18
                    radius: Math.max(Ui.radius, 8)
                    color: hitHover.hovered ? Ui.selection : Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.3)
                    border.color: Ui.line
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                    // results arrive one after another
                    opacity: 0
                    transform: Translate { id: slide; y: 8 }
                    Component.onCompleted: appear.start()
                    SequentialAnimation {
                        id: appear
                        PauseAnimation { duration: hit.index * 45 }
                        ParallelAnimation {
                            NumberAnimation { target: hit; property: "opacity"; to: 1; duration: Ui.slow; easing.type: Easing.OutCubic }
                            NumberAnimation { target: slide; property: "y"; to: 0; duration: Ui.slow; easing.type: Easing.OutCubic }
                        }
                    }
                    ColumnLayout {
                        id: hitCol
                        x: 12; y: 9
                        width: parent.width - 24
                        spacing: 3
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            Text {
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                text: hit.modelData.title
                                color: hitHover.hovered ? Ui.link : Ui.strong
                                font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }
                            Icon { name: "external-link"; size: 13; color: Ui.muted; opacity: hitHover.hovered ? 1 : 0; Behavior on opacity { NumberAnimation { duration: Ui.fast } } }
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: hit.modelData.url
                            color: Ui.link; font.pixelSize: Ui.fontSmall; font.family: Ui.mono
                            elide: Text.ElideMiddle
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            visible: text !== ""
                            text: hit.modelData.snippet
                            color: Ui.text; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
                            maximumLineCount: 3; elide: Text.ElideRight
                        }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 4
                            Repeater {
                                model: hit.modelData.engines || []
                                Chip { required property string modelData; text: modelData; tint: Ui.accent }
                            }
                            Chip { visible: !!hit.modelData.published; icon: "calendar-clock"; text: hit.modelData.published || "" }
                        }
                    }
                    HoverHandler { id: hitHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: backend.openLink(hit.modelData.url) }
                    KeyPress { inset: false; onPressed: backend.openLink(hit.modelData.url) }
                }
            }
        }
    }

    ErrorBanner { text: pane.err; onDismissed: pane.err = "" }
}
