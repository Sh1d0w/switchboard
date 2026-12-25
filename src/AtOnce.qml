import QtQuick

// A note beside a section's title that what's in it acts at once, without waiting for the
// panel's Save (secrets and connected tools in Project settings).
Row {
    spacing: 5
    Icon { anchors.verticalCenter: parent.verticalCenter; name: "zap"; size: 12; color: Ui.muted }
    Text { anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText; text: qsTr("Applies at once"); color: Ui.secondary; font.pixelSize: Ui.fontSmall }
}
