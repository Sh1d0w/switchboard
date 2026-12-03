import QtQuick
import QtQuick.Layouts

// After a restore: the people and machines that came back with the backup. Only admins may
// sign in until one has looked: keep or disable each person, keep or remove each machine,
// then let everyone else sign in.
ColumnLayout {
    id: review
    spacing: 12
    property var users: []
    property var machines: []
    property var choice: ({}) // id -> "keep" | "disable" | "remove"
    property bool busy: false
    property string err: ""

    function load() {
        backend.request("GET", "/auth/restore-review", null, (e, r) => {
            if (e) { review.err = e; return }
            review.users = r.users || []
            review.machines = r.machines || []
            const c = {}
            for (const u of review.users) c[u.id] = u.disabled ? "disable" : "keep"
            for (const m of review.machines) c[m.id] = "keep"
            review.choice = c
        })
    }
    function pick(id, v) { const c = Object.assign({}, choice); c[id] = v; choice = c }
    // each change in turn (a refusal stops there: the last admin, say), then done
    function finish() {
        err = ""; busy = true
        const steps = []
        for (const u of users)
            if ((choice[u.id] === "disable") !== !!u.disabled)
                steps.push(["PATCH", "/users/" + u.id, { disabled: choice[u.id] === "disable" }])
        for (const m of machines)
            if (choice[m.id] === "remove")
                steps.push(["DELETE", "/machines/" + m.id + "?force=1", null])
        steps.push(["POST", "/auth/restore-review/done", null])
        const next = () => {
            const s = steps.shift()
            if (!s) { review.busy = false; backend.accountDone(); return }
            backend.request(s[0], s[1], s[2], (e) => {
                if (e) { review.busy = false; review.err = e; review.load(); return }
                next()
            })
        }
        next()
    }

    Text { textFormat: Text.PlainText; text: qsTr("Who may sign in?"); color: Ui.strong; font.pixelSize: 24; font.weight: Font.DemiBold }
    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        Layout.bottomMargin: 6
        text: qsTr("This server was restored from a backup, and every sign-in and token ended. Only admins can sign in until you've checked who and what came back with it.")
        color: Ui.muted; font.pixelSize: Ui.fontBody + 1; wrapMode: Text.Wrap
    }
    SettingsSection {
        title: qsTr("People")
        SettingsCard {
            padding: 0
            spacing: 0
            Repeater {
                model: review.users
                SettingsListRow {
                    required property var modelData
                    required property int index
                    divider: index > 0
                    title: modelData.display || modelData.name
                    subtitle: "@" + modelData.name + (modelData.id === backend.user.id ? qsTr(" · you") : "") + " · " + qsTr("last seen %1").arg(Ui.ago(modelData.last_seen))
                    badges: Chip { visible: modelData.admin; text: qsTr("Admin"); tint: Ui.accent }
                    trailingWidth: 170
                    trailing: Segmented {
                        Layout.preferredWidth: 170
                        small: true
                        enabled: modelData.id !== backend.user.id
                        options: [{ key: "keep", label: qsTr("Keep") }, { key: "disable", label: qsTr("Disable") }]
                        tints: ({ disable: Ui.bad })
                        current: review.choice[modelData.id] || "keep"
                        onPicked: (k) => review.pick(modelData.id, k)
                    }
                }
            }
        }
    }
    SettingsSection {
        visible: review.machines.length > 0
        title: qsTr("Machines")
        SettingsCard {
            padding: 0
            spacing: 0
            Repeater {
                model: review.machines
                SettingsListRow {
                    required property var modelData
                    required property int index
                    divider: index > 0
                    title: modelData.name
                    subtitle: qsTr("last seen %1").arg(Ui.ago(modelData.last_seen))
                    trailingWidth: 170
                    trailing: Segmented {
                        Layout.preferredWidth: 170
                        small: true
                        options: [{ key: "keep", label: qsTr("Keep") }, { key: "remove", label: qsTr("Remove") }]
                        tints: ({ remove: Ui.bad })
                        current: review.choice[modelData.id] || "keep"
                        onPicked: (k) => review.pick(modelData.id, k)
                    }
                }
            }
        }
    }
    Text {
        textFormat: Text.PlainText
        visible: review.err !== ""
        Layout.fillWidth: true
        text: review.err
        color: Ui.bad; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
    }
    PrimaryButton {
        objectName: "reviewDone"
        Layout.topMargin: 6
        text: qsTr("Done: let people sign in")
        busy: review.busy
        onClicked: review.finish()
    }
    Component.onCompleted: load()
}
