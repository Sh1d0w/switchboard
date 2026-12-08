import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// How full the chat's context is, and how fast the model decodes (over its recent answers),
// e.g. a short bar, then "42k / 128k · 58 tok/s". Hovering it opens the context panel: the
// used/limit headline, the compaction threshold, and where the context actually goes (the
// server's per-category breakdown). The agent compacts the conversation before it's full.
Row {
    id: g
    property var stats: ({})
    readonly property real used: stats.limit ? Math.min(1, stats.context / stats.limit) : 0
    readonly property color tint: used > 0.85 ? Ui.bad : used > 0.6 ? Ui.warn : Ui.accent
    visible: stats.limit !== undefined
    spacing: 6

    // The panel's geometry and its per-category data.
    readonly property int panelW: 420
    readonly property int innerW: 388 // panelW less the 16px side padding each side
    readonly property var breakdown: stats.breakdown || null
    readonly property int compactAt: stats.compact_at || 0
    readonly property bool hasBreakdown: breakdown !== null

    function k(n) { return n >= 1e6 ? (n / 1e6).toLocaleString(Qt.locale(), 'f', n >= 1e7 ? 0 : 1) + "M" : n >= 1000 ? Math.round(n / 1000) + "k" : String(n || 0) }
    // The panel's ≈-figures: one decimal for the category rows ("≈20.0k"), fixed to a dot so
    // they read the same in every locale. The threshold and cache line use k() (whole "k").
    function kt(n) { n = n || 0; return n >= 1e6 ? (n / 1e6).toFixed(n >= 1e7 ? 0 : 1) + "M" : n >= 1000 ? (n / 1000).toFixed(1) + "k" : String(n) }
    function full(n) { return Number(n || 0).toLocaleString(Qt.locale(), 'f', 0) }

    // Category colours, theme only — never the accent, red or yellow, which belong to the
    // gauge's states. (Ui.link is the theme's cyan, Ui.ok its green, Ui.agent its magenta.)
    readonly property color convColor: Qt.rgba(Ui.strong.r, Ui.strong.g, Ui.strong.b, 0.5)
    readonly property color instrColor: Ui.muted
    readonly property color agentColor: Ui.link
    readonly property color toolResColor: Ui.ok
    readonly property color mcpColor: Qt.lighter(Ui.link, 1.35)
    readonly property color sysColor: Ui.lineBase
    readonly property color outColor: Ui.agent

    // The rows and the stacked bar, in the order the panel shows them. The last answer is the
    // vendor's exact output, not an estimate; the rest are the server's ≈-scaled categories.
    readonly property var categories: {
        if (!hasBreakdown)
            return []
        const total = stats.context || 0
        const mk = (label, color, value, est) => ({ label, color, value: value || 0, est, share: total ? (value || 0) / total : 0 })
        return [
            mk(qsTr("Conversation"), convColor, breakdown.conversation, true),
            mk(qsTr("Instructions (AGENTS.md, memory)"), instrColor, breakdown.instructions, true),
            mk(qsTr("Agent tools"), agentColor, breakdown.agent_tools, true),
            mk(qsTr("Tool results"), toolResColor, breakdown.tool_results, true),
            mk(qsTr("Switchboard & MCP tools"), mcpColor, breakdown.mcp_tools, true),
            mk(qsTr("System prompt"), sysColor, breakdown.system, true),
            mk(qsTr("Last answer"), outColor, stats.output, false),
        ]
    }

    Rectangle { // the gauge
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
        textFormat: Text.PlainText
        anchors.verticalCenter: parent.verticalCenter
        text: g.k(g.stats.context) + " / " + g.k(g.stats.limit) + (g.stats.known ? "" : "?")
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
        background: null // the panel draws its own surface, border and shadow
        contentItem: Item {
            readonly property int padTop: 14
            readonly property int padBottom: 12
            readonly property int side: 16
            implicitWidth: 420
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
                x: 16
                y: 14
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
                        font.pixelSize: 19
                        font.bold: true
                        font.family: Ui.mono
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.alignment: Qt.AlignVCenter
                        text: "/ " + g.full(g.stats.limit) + " " + qsTr("tokens")
                        color: Ui.muted
                        font.pixelSize: 11
                    }
                    Item { Layout.fillWidth: true }
                    Text {
                        textFormat: Text.PlainText
                        Layout.alignment: Qt.AlignVCenter
                        text: Math.round(g.used * 100) + "%"
                        color: Ui.accent
                        font.pixelSize: 13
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
                    font.pixelSize: 11
                    wrapMode: Text.WordWrap
                }

                // Usage bar, with the compaction threshold tick.
                Item {
                    Layout.fillWidth: true
                    Layout.topMargin: 10
                    height: 12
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
                    text: qsTr("summarises at ≈%1").arg(g.k(g.compactAt))
                    color: Ui.muted
                    font.pixelSize: 11
                }

                // The category breakdown: a stacked bar, the cache split, and the rows.
                ColumnLayout {
                    Layout.fillWidth: true
                    visible: g.hasBreakdown
                    spacing: 0

                    // Stacked bar: 100% is what is used now. The segments' shares add to 1,
                    // so they fill the width; the container clips them to its rounded ends.
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.topMargin: 10
                        height: 7
                        radius: 4
                        clip: true
                        color: "transparent"
                        Row {
                            width: parent.width
                            height: parent.height
                            spacing: 0
                            Repeater {
                                model: g.categories
                                delegate: Rectangle {
                                    required property var modelData
                                    width: modelData.share * g.innerW
                                    height: 7
                                    color: modelData.color
                                }
                            }
                        }
                    }
                    Text {
                        textFormat: Text.PlainText
                        visible: g.hasBreakdown && ((g.breakdown.cached || 0) > 0 || (g.breakdown.new || 0) > 0)
                        Layout.topMargin: 6
                        text: qsTr("≈%1 of the input came from cache · ≈%2 new").arg(g.k(g.breakdown ? g.breakdown.cached : 0)).arg(g.k(g.breakdown ? g.breakdown.new : 0))
                        color: Ui.muted
                        font.pixelSize: 11
                    }

                    // One row per category: swatch, name, share bar, ≈tokens, share.
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: 8
                        spacing: 0
                        Repeater {
                            model: g.categories
                            delegate: RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                height: 26
                                spacing: 6
                                Rectangle { // swatch
                                    width: 9; height: 9; radius: 3
                                    color: modelData.color
                                    Layout.alignment: Qt.AlignVCenter
                                }
                                Text { // name
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    Layout.alignment: Qt.AlignVCenter
                                    text: modelData.label
                                    color: Ui.text
                                    font.pixelSize: 13
                                    elide: Text.ElideRight
                                }
                                Item { // share bar
                                    width: 48; height: 5
                                    Layout.alignment: Qt.AlignVCenter
                                    Rectangle {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: parent.width; height: 5; radius: 3
                                        color: Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.25)
                                        Rectangle {
                                            width: Math.max(2, parent.width * modelData.share)
                                            height: parent.height; radius: 3
                                            color: modelData.color
                                        }
                                    }
                                }
                                Text { // ≈tokens
                                    textFormat: Text.PlainText
                                    Layout.alignment: Qt.AlignVCenter
                                    Layout.preferredWidth: 46
                                    horizontalAlignment: Text.AlignRight
                                    text: (modelData.est ? "≈" : "") + g.kt(modelData.value)
                                    color: Ui.strong
                                    font.pixelSize: 11
                                    font.family: Ui.mono
                                }
                                Text { // share
                                    textFormat: Text.PlainText
                                    Layout.alignment: Qt.AlignVCenter
                                    Layout.preferredWidth: 30
                                    horizontalAlignment: Text.AlignRight
                                    text: Math.round(modelData.share * 100) + "%"
                                    color: Ui.muted
                                    font.pixelSize: 11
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
                            parts.push(qsTr("first token %1 s").arg((g.stats.ttft_ms / 1000).toLocaleString(Qt.locale(), 'f', 1)))
                        if (g.stats.compactions > 0)
                            parts.push(qsTr("summarised %1×").arg(g.stats.compactions))
                        return parts.join(" · ")
                    }
                    color: Ui.muted
                    font.pixelSize: 11
                    font.family: Ui.mono
                    wrapMode: Text.WordWrap
                }
            }
        }
    }
}
