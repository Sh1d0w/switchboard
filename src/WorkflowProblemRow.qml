import QtQuick
import QtQuick.Layouts

// One thing that keeps a proposed workflow from running (switchboard-core: wfProblem); its block is
// named by title when the graph has one, as `block` is the block's id.
RowLayout {
    id: row
    property var problem: ({})
    property var graph: ({})
    readonly property string where: {
        const id = problem.block || ""
        if (!id)
            return problem.edge || ""
        const b = ((graph || {}).blocks || []).find(x => x.id === id)
        return (b && b.title) || id
    }
    Layout.fillWidth: true
    spacing: 6
    Icon { name: "triangle-alert"; size: 13; color: Ui.warn; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
    Text {
        objectName: "workflowProblem"
        Layout.fillWidth: true
        textFormat: Text.PlainText
        text: (row.where ? row.where + ": " : "") + (row.problem.message || "")
        color: Ui.muted; font.pixelSize: Ui.fontSmall + 1
        wrapMode: Text.Wrap
    }
}
