import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Settings → Notifications (this computer only, kept in the app's preferences): how agents reach
// you while you're elsewhere, a desktop notification with a chime, either alone, or nothing;
// and for what. The notifier (src/notifier.cpp) decides; this page only sets it.
ColumnLayout {
    id: pane
    spacing: 28
    readonly property var modes: ["off", "sound", "silent", "both"]
    readonly property bool shows: notifier.mode === "silent" || notifier.mode === "both"

    SettingsSection {
        title: qsTr("Notify me")
        SettingsCard {
            padding: 0
            spacing: 0
            SettingRow {
                title: qsTr("Notifications")
                description: qsTr("A desktop notification with a short chime, either of them alone, or nothing.")
                hint: qsTr("Nothing is told about the chat you're looking at. Several things at once make one notification. It closes after 5 seconds, or once answered, here or on another device. What waits stays in Needs you.")
                hintDoc: "how-to/notifications.md"
                controlWidth: 230
                Select {
                    objectName: "notifyMode"
                    Layout.preferredWidth: 220
                    model: [qsTr("Off"), qsTr("Sound only"), qsTr("Notification only"), qsTr("Sound and notification")]
                    currentIndex: Math.max(0, pane.modes.indexOf(notifier.mode))
                    onActivated: (i) => notifier.mode = pane.modes[i]
                    Accessible.name: qsTr("Notifications: %1").arg(currentText)
                    Accessible.description: qsTr("A desktop notification with a short chime, either of them alone, or nothing.")
                }
                below: [
                    RowLayout { // no notification service on this desktop: the chime at most
                        objectName: "notifyUnavailable"
                        visible: pane.shows && !notifier.available
                        Layout.fillWidth: true
                        spacing: 8
                        Icon { name: "info"; size: 14; color: Ui.muted; Layout.alignment: Qt.AlignTop; Layout.topMargin: 2 }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            text: notifier.mode === "silent" ? qsTr("No notification service answers on this desktop, so nothing shows.")
                                : qsTr("No notification service answers on this desktop, so only the sound plays.")
                            color: Ui.muted
                            font.pixelSize: Ui.fontBody
                        }
                    }
                ]
            }
        }
    }

    SettingsSection {
        title: qsTr("What notifies")
        enabled: notifier.mode !== "off" // (the switches dim themselves: no second dimming over them)
        SettingsCard {
            padding: 0
            spacing: 0
            SettingRow {
                title: qsTr("Needs you")
                description: qsTr("Questions and approvals from your agents, sign-ins and automations that couldn't start.")
                controlWidth: 60
                MiniSwitch {
                    objectName: "notifyNeedsYou"
                    label: qsTr("Needs you")
                    checked: notifier.needsYou
                    onToggled: (on) => notifier.needsYou = on
                }
            }
            SettingRow {
                divider: true
                title: qsTr("Agent finished")
                description: qsTr("A chat you started finished its turn, and none of its agents is still working.")
                controlWidth: 60
                MiniSwitch {
                    objectName: "notifyFinished"
                    label: qsTr("Agent finished")
                    checked: notifier.finished
                    onToggled: (on) => notifier.finished = on
                }
            }
            SettingRow {
                divider: true
                title: qsTr("Approval requests from your other devices")
                description: qsTr("Another Owner device asks to confirm a risky change. Shown as a notification even with Sound only.")
                controlWidth: 60
                MiniSwitch {
                    objectName: "notifyApprovals"
                    label: qsTr("Approval requests from your other devices")
                    checked: notifier.approvals
                    onToggled: (on) => notifier.approvals = on
                }
            }
        }
    }

    RowLayout {
        spacing: 12
        PrimaryButton {
            objectName: "notifyTest"
            text: qsTr("Test notification")
            icon: "bell"
            quiet: true
            enabled: notifier.mode !== "off"
            onClicked: notifier.test()
        }
        Text {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: notifier.mode === "off" ? qsTr("Notifications are off.")
                : notifier.mode === "silent" ? (notifier.available ? qsTr("Shows a notification, without the chime.") : qsTr("Shows nothing here."))
                : notifier.mode === "sound" || !notifier.available ? qsTr("Plays the chime.")
                : qsTr("Shows a notification and plays the chime.")
            color: Ui.muted
            font.pixelSize: Ui.fontBody
        }
    }
}
