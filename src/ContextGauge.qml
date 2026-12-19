import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// How full the chat's context is, and how fast the model decodes (over its recent answers),
// e.g. a short bar, then "42k / 128k · 58 tok/s". Hovering it opens the context panel: the
// used/limit headline, the compaction threshold, and where the context actually goes (the
// server's per-category breakdown). The agent compacts the conversation before it's full.
//   compact: the header's speed readout — gauge icon and tok/s alone, the used/size stays in the panel.
Row {
    id: g
    property var stats: ({})
    property bool compact: false
    readonly property real used: stats.limit ? Math.min(1, stats.context / stats.limit) : 0
    readonly property color tint: used > 0.85 ? Ui.bad : used > 0.6 ? Ui.warn : Ui.accent
    visible: stats.limit !== undefined
    spacing: 6
    // The compact readout's width at three figures ("120 tok/s"; the mono font's digits are
    // all one width): the chat header measures its form with this, never with the figure
    // showing, so the speed changing doesn't flip the form.
    readonly property real compactWidest: 12 + spacing + Math.ceil(speedFm.advanceWidth(qsTr("%1 tok/s").arg("000")))
    FontMetrics { id: speedFm; font.family: Ui.mono; font.pixelSize: Ui.fontSmall }

    Icon {
        visible: g.compact
        anchors.verticalCenter: parent.verticalCenter
        name: "gauge"
        size: 12
        color: Ui.muted
    }

    // The panel's geometry and its per-category data.
    // 440 px, or wider when the font needs it: every row's name shows whole (the row's other
    // parts take 219 px of it: the sides, swatch, share bar, ≈tokens, share and their spacing)
    readonly property int panelWidth: Math.max(440, Math.ceil(longestName) + 219)
    readonly property real longestName: nameProbe.implicitWidth
    // the rows' names, unseen, set as the rows set them: the widest is what the panel must fit
    Column {
        id: nameProbe
        visible: false
        Repeater {
            model: g.rows
            Text {
                required property var modelData
                textFormat: Text.PlainText
                text: modelData.label
                font.pixelSize: Ui.fontBody
            }
        }
    }
    readonly property int side: 16 // the panel's side padding
    readonly property int innerW: panelWidth - 2 * side
    readonly property var breakdown: stats.breakdown || null
    readonly property int compactAt: stats.compact_at || 0
    readonly property bool hasBreakdown: breakdown !== null
    // where the context restarts: the agent summarises it, or (the coordinator) starts afresh
    readonly property bool refreshes: stats.compact_kind === "refresh"

    // The gauge's own figures (the header, the threshold and cache lines): rounded thousands,
    // then millions with one decimal ("1.2M", "12M"), a dot in every locale, as on the rows
    // (kt) and Android. (Each step starts where the one below would round up into it: 999,600
    // is "1.0M", not "1000k"; 9,960,000 is "10M", not "10.0M".)
    function k(n) {
        n = n || 0
        return n >= 9950000 ? Math.round(n / 1e6) + "M" : n >= 999500 ? (n / 1e6).toFixed(1) + "M"
             : n >= 1000 ? Math.round(n / 1000) + "k" : String(n)
    }
    // The rows' figures, the same rule on Android: one decimal below 100k ("54.2k"), whole
    // thousands to a million ("150k"), then millions ("1.2M", "12M"); a dot in every locale.
    // Each step starts where the one below would round up into it: 99,960 is "100k", not
    // "100.0k"; 999,600 is "1.0M", not "1000k"; 9,960,000 is "10M", not "10.0M".
    function kt(n) {
        n = n || 0
        return n >= 9950000 ? Math.round(n / 1e6) + "M" : n >= 999500 ? (n / 1e6).toFixed(1) + "M"
             : n >= 99950 ? Math.round(n / 1000) + "k" : n >= 1000 ? (n / 1000).toFixed(1) + "k" : String(n)
    }
    function full(n) { return Number(n || 0).toLocaleString(Qt.locale(), 'f', 0) }
    // a colour t of the way from a to b, opaque (so a swatch and a bar read the same on any surface)
    function mix(a, b, t) { return Qt.rgba(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, 1) }

    // Category colours, theme only — never the accent, red or yellow, which belong to the
    // gauge's states. (Ui.link is the theme's cyan, Ui.ok its green, Ui.agent its magenta.)
    // The three greys step from the ink toward the panel's surface, in the same order in a
    // dark and a light theme (and on Android): Conversation strongest, System faintest.
    readonly property color convColor: mix(Ui.strong, Ui.surface, 0.3)
    readonly property color instrColor: mix(Ui.strong, Ui.surface, 0.55)
    readonly property color sysColor: mix(Ui.strong, Ui.surface, 0.75)
    readonly property color agentColor: Ui.link
    readonly property color toolResColor: Ui.ok
    readonly property color mcpColor: Qt.lighter(Ui.link, 1.35)
    readonly property color outColor: Ui.agent

    // The categories in prompt order — how a request is composed, and how the stacked bar
    // reads left to right. The last answer is the vendor's exact output, not an estimate; the
    // rest are the server's ≈-scaled categories.
    readonly property var categories: {
        if (!hasBreakdown)
            return []
        const total = stats.context || 0
        const mk = (key, label, color, value, est) => ({ key, label, color, value: value || 0, est, share: total ? (value || 0) / total : 0 })
        return [
            mk("system", qsTr("System prompt"), sysColor, breakdown.system, true),
            mk("instructions", qsTr("Instructions (AGENTS.md, memory)"), instrColor, breakdown.instructions, true),
            mk("agent_tools", qsTr("Agent tools"), agentColor, breakdown.agent_tools, true),
            mk("mcp_tools", qsTr("Switchboard & MCP tools"), mcpColor, breakdown.mcp_tools, true),
            mk("conversation", qsTr("Conversation"), convColor, breakdown.conversation, true),
            mk("tool_results", qsTr("Tool results"), toolResColor, breakdown.tool_results, true),
            mk("last_answer", qsTr("Last answer"), outColor, stats.output, false),
        ]
    }
    // the rows: biggest first (a tie keeps the prompt order); a category at 0 keeps its row
    readonly property var rows: categories.map((c, i) => ({ c, i })).sort((a, b) => b.c.value - a.c.value || a.i - b.i).map(x => x.c)
    // the stacked bar: the categories with tokens, in prompt order; 100% is what they add up to
    readonly property var stack: categories.filter(c => c.value > 0)
    readonly property real stackTotal: stack.reduce((sum, c) => sum + c.value, 0)

    Rectangle { // the gauge
        visible: !g.compact
        anchors.verticalCenter: parent.verticalCenter
        width: 46; height: 6; radius: 3
        color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.25)
        Rectangle {
            width: Math.max(parent.height, parent.width * g.used)
            height: parent.height
            radius: 3
            color: g.tint
            Behavior on width { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } }
            Behavior on color { ColorAnimation { duration: Ui.normal } }
        }
    }
    Text {
        objectName: "ctxText"
        textFormat: Text.PlainText
        anchors.verticalCenter: parent.verticalCenter
        text: g.compact
              ? (g.stats.tps > 0 ? qsTr("%1 tok/s").arg(Math.round(g.stats.tps)) : "–")
              : g.k(g.stats.context) + " / " + g.k(g.stats.limit) + (g.stats.known ? "" : "?")
                + (g.stats.tps > 0 ? "  ·  " + qsTr("%1 tok/s").arg(Math.round(g.stats.tps)) : "")
        color: Ui.muted
        font.pixelSize: Ui.fontSmall
        font.family: Ui.mono
    }
    HoverHandler { id: gh }

    ToolTip {
        id: ctxTip
        objectName: "ctxTip"
        visible: gh.hovered
        delay: 300
        padding: 0
        width: implicitWidth // (the panel's own width: wider than the style's cap)
        margins: 8 // (kept inside the window, whichever the style)
        background: null // the panel draws its own surface, border and shadow
        // Below the gauge, centred on it, or above it when the window has no room below:
        // never over the gauge, so the hover that holds it open stays on the gauge.
        // (y stays bound to the height: a breakdown arriving while the panel is open above the
        // gauge grows it upward, not down over the gauge)
        property bool below: true
        y: below ? g.height + 8 : -implicitHeight - 8
        onAboutToShow: {
            const top = g.mapToItem(null, 0, 0).y
            below = top + g.height + 8 + implicitHeight + margins <= (g.Window.height || Infinity)
            x = (g.width - implicitWidth) / 2
        }
        contentItem: Item {
            readonly property int padTop: 14
            readonly property int padBottom: 12
            implicitWidth: g.panelWidth
            implicitHeight: col.implicitHeight + padTop + padBottom
            SoftShadow { // the panel's drop shadow, under it
                anchors.fill: parent
                radius: 8
                offsetY: 10
                blur: 28
                color: Qt.rgba(0, 0, 0, 0.45)
            }
            Rectangle { // the panel
                anchors.fill: parent
                radius: 8
                color: Ui.surface
                border.color: Ui.line
                border.width: 1
            }
            ColumnLayout {
                id: col
                x: g.side
                y: parent.padTop
                width: g.innerW
                spacing: 0

                // Headline: used / limit tokens, and the percentage.
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    Text {
                        textFormat: Text.PlainText
                        text: g.full(g.stats.context)
                        color: Ui.strong
                        font.pixelSize: Ui.fontTitle
                        font.bold: true
                        font.family: Ui.mono
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.alignment: Qt.AlignVCenter
                        text: "/ " + g.full(g.stats.limit) + " " + qsTr("tokens")
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                    }
                    Item { Layout.fillWidth: true }
                    Text {
                        textFormat: Text.PlainText
                        Layout.alignment: Qt.AlignVCenter
                        text: Math.round(g.used * 100) + "%"
                        color: Ui.accent
                        font.pixelSize: Ui.fontBody
                        font.family: Ui.mono
                    }
                }
                Text {
                    textFormat: Text.PlainText
                    visible: g.stats.known === false
                    Layout.topMargin: 4
                    Layout.fillWidth: true
                    text: qsTr("The model's context size isn't known: set it in Settings → Models.")
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                    wrapMode: Text.WordWrap
                }

                // Usage bar, with the compaction threshold tick.
                Item {
                    Layout.fillWidth: true
                    Layout.topMargin: 10
                    Layout.preferredHeight: 12
                    Rectangle { // track
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width; height: 6; radius: 3
                        color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.25)
                        Rectangle { // fill
                            width: Math.max(6, parent.width * g.used)
                            height: parent.height; radius: 3
                            color: g.tint
                        }
                    }
                    Rectangle { // threshold tick
                        visible: g.compactAt > 0 && g.stats.limit > 0
                        anchors.verticalCenter: parent.verticalCenter
                        x: g.stats.limit ? parent.width * Math.min(1, g.compactAt / g.stats.limit) - 1 : 0
                        width: 2; height: 12; radius: 1
                        color: Ui.warn
                    }
                }
                Text {
                    textFormat: Text.PlainText
                    visible: g.compactAt > 0
                    Layout.topMargin: 6
                    text: g.refreshes ? qsTr("starts afresh at ≈%1").arg(g.k(g.compactAt)) : qsTr("summarises at ≈%1").arg(g.k(g.compactAt))
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                }

                // The category breakdown: a stacked bar, the cache split, and the rows.
                ColumnLayout {
                    Layout.fillWidth: true
                    visible: g.hasBreakdown
                    spacing: 0

                    // Stacked bar, in prompt order: 100% is what the categories add up to.
                    // Its rounded ends are the first and last segments' own outer corners
                    // (a clip would cut square: Qt Quick clips to the bounding box).
                    Row {
                        objectName: "ctxStack"
                        Layout.fillWidth: true
                        Layout.topMargin: 10
                        Layout.preferredHeight: 7
                        spacing: 0
                        Repeater {
                            model: g.stack
                            delegate: Rectangle {
                                required property var modelData
                                required property int index
                                readonly property string key: modelData.key
                                readonly property bool first: index === 0
                                readonly property bool last: index === g.stack.length - 1
                                objectName: "ctxSeg"
                                width: g.stackTotal > 0 ? modelData.value / g.stackTotal * g.innerW : 0
                                height: 7
                                color: modelData.color
                                topLeftRadius: first ? 3.5 : 0
                                bottomLeftRadius: first ? 3.5 : 0
                                topRightRadius: last ? 3.5 : 0
                                bottomRightRadius: last ? 3.5 : 0
                            }
                        }
                    }
                    Text {
                        textFormat: Text.PlainText
                        // the cache split, between the stack and the rows (as on Android): only
                        // when something came from cache; its "new" part only when there is any
                        visible: g.hasBreakdown && (g.breakdown.cached || 0) > 0
                        Layout.topMargin: 6
                        text: !visible ? "" : qsTr("≈%1 of the input came from cache").arg(g.k(g.breakdown.cached))
                              + ((g.breakdown.new || 0) > 0 ? " · " + qsTr("≈%1 new").arg(g.k(g.breakdown.new)) : "")
                        color: Ui.muted
                        font.pixelSize: Ui.fontSmall
                    }

                    // One row per category, biggest first: swatch, name, share bar, ≈tokens, share.
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: 8
                        spacing: 0
                        Repeater {
                            model: g.rows
                            delegate: RowLayout {
                                required property var modelData
                                readonly property string key: modelData.key
                                objectName: "ctxRow"
                                Layout.fillWidth: true
                                Layout.preferredHeight: 26
                                spacing: 8
                                Rectangle { // swatch
                                    Layout.preferredWidth: 9
                                    Layout.preferredHeight: 9
                                    radius: 3
                                    color: modelData.color
                                    Layout.alignment: Qt.AlignVCenter
                                }
                                Text { // name
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    Layout.alignment: Qt.AlignVCenter
                                    text: modelData.label
                                    color: Ui.text
                                    font.pixelSize: Ui.fontBody
                                    elide: Text.ElideRight
                                }
                                Rectangle { // share bar: its track, and the share filled (none at 0)
                                    Layout.preferredWidth: 60
                                    Layout.preferredHeight: 5
                                    Layout.alignment: Qt.AlignVCenter
                                    radius: 2.5
                                    color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.25)
                                    Rectangle {
                                        visible: modelData.value > 0
                                        width: Math.max(2, parent.width * Math.min(1, modelData.share))
                                        height: parent.height
                                        radius: 2.5
                                        color: modelData.color
                                    }
                                }
                                Text { // ≈tokens ("≈" for the estimates; the last answer is exact)
                                    textFormat: Text.PlainText
                                    Layout.alignment: Qt.AlignVCenter
                                    Layout.preferredWidth: 52
                                    horizontalAlignment: Text.AlignRight
                                    text: (modelData.est ? "≈" : "") + g.kt(modelData.value)
                                    color: Ui.strong
                                    font.pixelSize: Ui.fontSmall
                                    font.family: Ui.mono
                                }
                                Text { // share
                                    textFormat: Text.PlainText
                                    Layout.alignment: Qt.AlignVCenter
                                    Layout.preferredWidth: 34
                                    horizontalAlignment: Text.AlignRight
                                    text: Math.round(modelData.share * 100) + "%"
                                    color: Ui.muted
                                    font.pixelSize: Ui.fontSmall
                                    font.family: Ui.mono
                                }
                            }
                        }
                    }
                }

                // Meta line: speed, first token, compactions.
                Text {
                    textFormat: Text.PlainText
                    Layout.topMargin: 8
                    Layout.fillWidth: true
                    visible: (g.stats.tps > 0) || (g.stats.ttft_ms > 0) || (g.stats.compactions > 0)
                    text: {
                        const parts = []
                        if (g.stats.tps > 0)
                            parts.push(qsTr("%1 tok/s").arg(Math.round(g.stats.tps)))
                        if (g.stats.ttft_ms > 0)
                            parts.push(qsTr("first token %1 s").arg((g.stats.ttft_ms / 1000).toFixed(1))) // (a dot, as every figure here)
                        if (g.stats.compactions > 0)
                            parts.push(qsTr("summarised %1×").arg(g.stats.compactions))
                        return parts.join(" · ")
                    }
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall
                    font.family: Ui.mono
                    wrapMode: Text.WordWrap
                }
            }
        }
    }
}
