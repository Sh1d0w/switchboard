import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One section's page in a sectioned panel (Settings, Project settings): its own scroll, and
// a soft entrance when it's opened. In a wide pane its column stops at Ui.pageColumn, and the
// scrollbar stays at the pane's edge. Every page stays made while the panel is (what's typed
// in one survives a visit to another); only the current one shows.
//   PanelPage { current: dlg.tab === 0; ModelsPane { Layout.fillWidth: true } }
ScrollView {
    id: page
    property bool current: false
    default property alias content: col.data
    function scrollToTop() { ScrollBar.vertical.position = 0 }
    function scrollToEnd() { ScrollBar.vertical.position = 1 - ScrollBar.vertical.size }
    anchors.fill: parent
    visible: current
    clip: true
    contentWidth: availableWidth
    contentHeight: col.implicitHeight + 34
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical.width: 6
    onCurrentChanged: if (current) { scrollToTop(); enter.restart() }
    transform: Translate { id: shift }
    ParallelAnimation {
        id: enter
        NumberAnimation { target: page; property: "opacity"; from: 0; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
        NumberAnimation { target: shift; property: "y"; from: 8; to: 0; duration: Ui.slow; easing.type: Easing.OutCubic }
    }
    ColumnLayout {
        id: col
        objectName: "panelColumn"
        x: Ui.pageEdge(page.width)
        y: 14
        width: Math.min(Ui.pageColumn, page.availableWidth - 2 * x)
        spacing: 24
    }
}
