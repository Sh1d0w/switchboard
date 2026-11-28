pragma Singleton
import QtQuick

// Design tokens. Colours come from the live Omarchy theme; motion is short and
// eased so the app feels quick rather than animated for its own sake.
QtObject {
    readonly property color bg: theme.background
    readonly property color sidebar: theme.sunken
    readonly property color surface: theme.surface
    readonly property color raised: Qt.lighter(theme.surface, 1.12)
    readonly property color selection: theme.selection
    readonly property color line: Qt.rgba(lineBase.r, lineBase.g, lineBase.b, 0.55)
    readonly property color lineBase: theme.line
    readonly property color text: theme.foreground
    readonly property color strong: theme.strong
    readonly property color muted: theme.muted
    readonly property color accent: theme.accent
    readonly property color accentSoft: Qt.rgba(accent.r, accent.g, accent.b, 0.14)
    readonly property color accentText: theme.accentForeground
    readonly property color ok: theme.green
    readonly property color warn: theme.yellow
    readonly property color bad: theme.red
    readonly property color link: theme.cyan
    readonly property color agent: theme.magenta

    readonly property int radius: theme.radius
    readonly property int smallRadius: Math.min(4, theme.radius)

    readonly property int fontSmall: 11
    readonly property int fontBody: 13
    readonly property int fontLarge: 15
    readonly property int fontTitle: 19
    readonly property string mono: "monospace"

    readonly property int fast: 120
    readonly property int normal: 200
    readonly property int slow: 320

    // Agent-written markdown may embed images from anywhere. Show them as links instead
    // (the network guard would block the fetch anyway; this keeps the alt text readable).
    function safeMarkdown(s) {
        return (s || "").replace(/!\[([^\]]*)\]\(([^)]*)\)/g, "[▣ $1]($2)")
    }
}
