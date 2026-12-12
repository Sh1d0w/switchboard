import QtQuick
import QtQuick.Controls
import Switchboard

// What a chat runs beside it, as its kinds' icons (12 px, muted; accent while one gets ready or
// starts, yellow when one failed), from the chat's `resources` summary: agent cards and the
// Overview's agent rows show it after the state word. Nothing when it runs nothing.
Row {
    id: kinds
    objectName: "resourceKinds"
    property var summary: [] // the chat's [{kind, state}]
    readonly property var ks: Res.kinds(summary || [])
    readonly property string tip: Res.summaryTip(summary)
    visible: backend.resourcesSupported && ks.length > 0
    spacing: 3
    Repeater {
        model: kinds.ks
        Icon {
            required property string modelData
            name: Res.kindIcon(modelData)
            size: 12
            color: Res.summaryTint((kinds.summary || []).filter(s => s.kind === modelData))
        }
    }
    HoverHandler { id: kHover }
    ToolTip.visible: kHover.hovered && tip !== ""
    ToolTip.delay: 400
    ToolTip.text: tip
    Accessible.role: Accessible.StaticText
    Accessible.name: tip
}
