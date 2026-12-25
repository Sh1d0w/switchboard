import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Settings → Chat: how a chat's transcript looks (this app), and how long archived chats
// are kept (the server: retention).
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
                hint: qsTr("Off, a chat shows what the agent is doing as one live line per run of steps, then a short summary; messages between agents count as steps there, and agents it started appear as cards with their progress.")
                controlWidth: 60
                MiniSwitch {
                    checked: backend.showDetails
                    onToggled: (on) => backend.showDetails = on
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
                hint: qsTr("A chat left in the archive this long goes with its agents: transcript, branch, workspace and the attachments only it used. What was pushed or opened as a pull request on GitHub or GitLab stays, and so do project memory and artifacts other chats made. A chat holding unsaved work, or work that isn't in the project base or upstream yet, is never deleted.")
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
                        Text { textFormat: Text.PlainText; text: qsTr("Days (1 to 365)"); color: Ui.secondary; font.pixelSize: Ui.fontSmall + 1 }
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
