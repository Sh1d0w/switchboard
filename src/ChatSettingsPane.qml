import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Settings → Chat: how a chat's transcript and the window look, in this app.
ColumnLayout {
    id: pane
    spacing: 28
    SettingsSection {
        title: qsTr("Transcript")
        SettingsCard {
            padding: 0
            spacing: 0
            SettingRow {
                title: qsTr("Show every tool call and thought")
                description: qsTr("For debugging agents: every step, thought and message between agents. Off, each run is one live line, then a short summary.")
                hint: qsTr("Off, a run of steps shows as one live line, then a short summary. Agents it started show as cards with their progress.")
                controlWidth: 60
                MiniSwitch {
                    checked: backend.showDetails
                    onToggled: (on) => backend.showDetails = on
                }
            }
        }
    }

    SettingsSection {
        title: qsTr("Window")
        SettingsCard {
            padding: 0
            spacing: 0
            SettingRow {
                title: qsTr("Translucent surfaces")
                description: theme.blurs ? qsTr("The sidebar shows the desktop behind it, menus and dialogs the page behind them.")
                                         : qsTr("Menus and dialogs show the page behind them. The sidebar needs a desktop that blurs windows, such as Hyprland.")
                controlWidth: 60
                MiniSwitch {
                    objectName: "translucentSwitch"
                    checked: theme.translucent
                    onToggled: (on) => { Ui.slowGlass = 0; theme.translucent = on }
                }
            }
        }
    }
}
