import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Settings → Chat: how a chat's transcript and the window look (this app), and how long
// archived chats are kept (the server: retention).
ColumnLayout {
    id: pane
    spacing: 28
    property string err: ""
    // archived chats are deleted on their own after this many days (0: never)
    property int retention: 0
    readonly property var retentionDays: [0, 7, 14, 30, 90]
    function loadRetention() {
        backend.request("GET", "/settings/retention", null, (e, r) => {
            if (e) { pane.err = e; return }
            pane.err = ""
            pane.retention = r.days || 0
            showRetention()
        })
    }
    // the selector (and a custom number) as saved
    function showRetention() {
        const i = retentionDays.indexOf(retention)
        retSel.currentIndex = i >= 0 ? i : retentionDays.length // custom
        retCustom.text = i >= 0 ? "" : String(retention)
    }
    function saveRetention(days) {
        backend.request("PUT", "/settings/retention", { days: days }, (e) => {
            pane.err = e || ""
            if (e) { pane.showRetention(); return } // back to what's saved
            pane.retention = days
            backend.toast(days === 0 ? qsTr("Archived chats stay until you delete them")
                                     : qsTr("Archived chats are deleted after %1 days").arg(days))
        })
    }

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

    SettingsSection {
        title: qsTr("Archive")
        SettingsCard {
            padding: 0
            spacing: 0
            SettingRow {
                title: qsTr("Delete archived chats after")
                description: qsTr("A chat holding work that isn't saved or pushed yet is never deleted.")
                hint: qsTr("Its agents, transcript, branch and files go too. Pushed work, project memory and artifacts stay. A chat with unsaved work is never deleted.")
                hintDoc: "concepts/done-archive-retention.md"
                controlWidth: 160
                Select {
                    id: retSel
                    Layout.preferredWidth: 150
                    model: [qsTr("Never"), qsTr("7 days"), qsTr("14 days"), qsTr("30 days"), qsTr("90 days"), qsTr("Custom…")]
                    onActivated: (i) => {
                        if (i < pane.retentionDays.length) pane.saveRetention(pane.retentionDays[i])
                        else retCustom.forceActiveFocus() // saved with Enter or Set
                    }
                }
                below: [
                    RowLayout { // a number of days of one's own
                        visible: retSel.currentIndex === pane.retentionDays.length
                        Layout.alignment: Qt.AlignRight
                        spacing: 8
                        Text { textFormat: Text.PlainText; text: qsTr("Days (1 to 365)"); color: Ui.muted; font.pixelSize: Ui.fontBody }
                        Field {
                            id: retCustom
                            Layout.preferredWidth: 80
                            horizontalAlignment: TextInput.AlignRight
                            placeholderText: qsTr("days")
                            validator: IntValidator { bottom: 1; top: 365 }
                            onAccepted: retSet.clicked()
                        }
                        PrimaryButton {
                            id: retSet
                            text: qsTr("Set")
                            quiet: true
                            enabled: retCustom.acceptableInput && parseInt(retCustom.text) !== pane.retention
                            onClicked: if (enabled) pane.saveRetention(parseInt(retCustom.text))
                        }
                    }
                ]
            }
        }
    }

    ErrorBanner { text: pane.err; onDismissed: pane.err = "" }
}
