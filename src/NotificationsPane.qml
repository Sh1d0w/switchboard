import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Settings → Notifications (this computer only, kept in the app's preferences): how agents reach
// you while you're elsewhere, a desktop notification with a chime, the chime alone, or nothing;
// and for what. The notifier (src/notifier.cpp) decides; this page only sets it.
ColumnLayout {
    id: pane
    spacing: 28
    readonly property var modes: ["off", "sound", "both"]

    SettingsSection {
        title: qsTr("Notify me")
        SettingsCard {
            padding: 0
            spacing: 0
            SettingRow {
                title: qsTr("Notifications")
                description: qsTr("A desktop notification with a short chime, the chime alone, or nothing.")
                hint: qsTr("Nothing is told about the chat you're looking at while this window is in front. Several things at once make one notification, and one chime. Clicking a notification brings this window forward on that chat, or on Needs you. A notification goes once its question or approval is answered, here or on another device.")
                controlWidth: 230
                Select {
                    objectName: "notifyMode"
                    Layout.preferredWidth: 220
                    model: [qsTr("Off"), qsTr("Sound only"), qsTr("Sound and notification")]
                    currentIndex: Math.max(0, pane.modes.indexOf(notifier.mode))
                    onActivated: (i) => notifier.mode = pane.modes[i]
                    Accessible.name: qsTr("Notifications: %1").arg(currentText)
                    Accessible.description: qsTr("A desktop notification with a short chime, the chime alone, or nothing.")
                }
                below: [
                    RowLayout { // no notification service on this desktop: the chime alone
                        objectName: "notifyUnavailable"
                        visible: notifier.mode === "both" && !notifier.available
                        Layout.fillWidth: true
                        spacing: 8
                        Icon { name: "info"; size: 14; color: Ui.muted; Layout.alignment: Qt.AlignTop; Layout.topMargin: 2 }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            text: qsTr("No notification service answers on this desktop, so only the sound plays.")
                            color: Ui.secondary
                            font.pixelSize: Ui.fontSmall + 1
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
                description: qsTr("Another Owner device asks to confirm a risky change. Shown as a notification even with Sound only, until it's answered or expires.")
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
                : notifier.mode === "sound" || !notifier.available ? qsTr("Plays the chime.")
                : qsTr("Shows a notification and plays the chime.")
            color: Ui.secondary
            font.pixelSize: Ui.fontSmall + 1
        }
    }
}
