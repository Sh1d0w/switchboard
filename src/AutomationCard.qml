import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// An agent asks to create or change an automation. An automation runs on its own, without
// the user there, so nothing is saved until they've read it here: approve it as it is,
// decline it, or open it in the editor as a draft of their own. Everything the agent wrote
// shows as plain text.
Rectangle {
    id: card
    property var meta: ({})
    property bool pending: false
    property string status: "pending"
    property bool expanded: false
    readonly property var p: meta.proposal || ({})
    readonly property var before: meta.before || null
    readonly property bool editing: meta.op === "edit"
    readonly property var changed: meta.changed || []
    readonly property string zone: p.tz || meta.tz || backend.serverTz
    readonly property string outcome: meta.outcome || ""
    // what its runs may do on their own (the user's toggles; an edit keeps the current ones)
    readonly property bool canPush: !!(p.allow_push || p.allow_pr || (before && (before.allow_push || before.allow_pr)))
    readonly property bool canPR: !!(p.allow_pr || (before && before.allow_pr))
    implicitHeight: col.implicitHeight + 28
    radius: Math.max(Ui.radius, 12)
    color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, pending ? 0.08 : 0.03)
    border.color: Qt.rgba(Ui.warn.r, Ui.warn.g, Ui.warn.b, pending ? 0.5 : 0.18)
    opacity: pending ? 1 : 0.85
    Behavior on color { ColorAnimation { duration: Ui.normal } }
    Behavior on border.color { ColorAnimation { duration: Ui.normal } }
    Behavior on opacity { NumberAnimation { duration: Ui.normal } }

    function when(a) { return a ? schedule.describe(a.cron || "", a.once_at || 0, a.tz || backend.serverTz) : "" }
    function reposText(a) { return !a || !a.repos || a.repos.length === 0 ? qsTr("all repositories") : a.repos.join(", ") }
    function modelText(a) { return !a || !a.model ? qsTr("project's default model") : (backend.models, backend.providers, backend.modelText(a.model)) }
    function modeText(a) { return a && a.mode === "chat" ? qsTr("its own chat") : qsTr("agent under the coordinator") }
    function notifyText(a) { return ({ never: qsTr("never tells you"), always: qsTr("tells you every time"), attention: qsTr("tells you when it needs you") })[(a && a.notify) || "attention"] }
    function afterText(a) { return a && a.after === "keep" ? qsTr("stays open until you mark it done") : qsTr("archived when done") }
    // the fields an edit changes, in words: [{label, old, new}]
    readonly property var diffs: {
        if (!editing || !before) return []
        const out = [], seen = {}
        const add = (key, label, fn) => { if (changed.indexOf(key) >= 0 && !seen[label]) { seen[label] = true; out.push({ label: label, old: fn(before), now: fn(p) }) } }
        add("name", qsTr("Name"), a => a.name || "")
        for (const k of ["cron", "once_at", "tz"]) add(k, qsTr("When"), a => card.when(a) + (a.tz ? " (" + a.tz + ")" : ""))
        add("repos", qsTr("Repositories"), reposText)
        add("model", qsTr("Model"), modelText)
        add("mode", qsTr("Runs as"), modeText)
        add("notify", qsTr("Tells you"), notifyText)
        add("after", qsTr("After the run"), afterText)
        add("enabled", qsTr("Switched"), a => a.enabled ? qsTr("on") : qsTr("paused"))
        return out
    }

    ColumnLayout {
        id: col
        x: 16; y: 14
        width: parent.width - 32
        spacing: 9

        RowLayout {
            spacing: 8
            Icon { name: "calendar-clock"; size: 16; color: Ui.warn }
            Text {
                textFormat: Text.PlainText
                text: card.editing ? qsTr("The agent wants to change an automation") : qsTr("The agent wants to create an automation")
                color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
            }
        }
        // name · project
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Text {
                Layout.maximumWidth: card.width - 160
                textFormat: Text.PlainText // agent-written
                text: card.p.name || ""
                color: Ui.strong
                font.pixelSize: Ui.fontLarge
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: "·  " + (card.meta.project_name || "")
                color: Ui.muted
                font.pixelSize: Ui.fontBody
                elide: Text.ElideRight
            }
        }
        // when, and the next run
        RowLayout {
            spacing: 7
            Icon { name: "clock"; size: 14; color: Ui.accent }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: card.when(card.p) + "  (" + card.zone + ")"
                      + (card.meta.next && card.meta.next.length ? "  ·  " + qsTr("next %1").arg(schedule.when(card.meta.next[0], card.zone)) : "")
                color: Ui.text
                font.pixelSize: Ui.fontSmall + 1
            }
        }
        Flow { // what else it sets
            Layout.fillWidth: true
            spacing: 6
            Chip { icon: "folder-git-2"; text: card.reposText(card.p); implicitHeight: 22 }
            Chip { icon: "cpu"; text: card.modelText(card.p); implicitHeight: 22 }
            Chip { icon: card.p.mode === "chat" ? "message-square" : "users"; text: card.modeText(card.p); implicitHeight: 22 }
            Chip { icon: "bell"; text: card.notifyText(card.p); implicitHeight: 22 }
            Chip { icon: "archive"; text: card.afterText(card.p); implicitHeight: 22 }
            Chip { // a new one: whether it starts on
                visible: !card.editing
                icon: card.p.enabled === false ? "pause" : "play"
                text: card.p.enabled === false ? qsTr("created paused") : qsTr("starts on")
                implicitHeight: 22
            }
        }

        // an edit: what changes, old → new
        Repeater {
            model: card.diffs
            RowLayout {
                required property var modelData
                Layout.fillWidth: true
                spacing: 6
                Text { textFormat: Text.PlainText; text: modelData.label; color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; Layout.preferredWidth: 92 }
                Text {
                    Layout.maximumWidth: (card.width - 160) / 2
                    textFormat: Text.PlainText
                    text: modelData.old
                    color: Ui.muted
                    font.pixelSize: Ui.fontSmall + 1
                    font.strikeout: true
                    elide: Text.ElideRight
                }
                Icon { name: "arrow-right"; size: 12; color: Ui.muted }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: modelData.now
                    color: Ui.strong
                    font.pixelSize: Ui.fontSmall + 1
                    elide: Text.ElideRight
                }
            }
        }

        // the instructions (before and after, for an edit that changes them)
        Text {
            visible: card.editing && card.changed.indexOf("task") >= 0
            textFormat: Text.PlainText
            text: qsTr("Instructions, before and after")
            color: Ui.muted
            font.pixelSize: Ui.fontSmall + 1
        }
        Rectangle {
            visible: card.editing && card.changed.indexOf("task") >= 0 && !!card.before
            Layout.fillWidth: true
            implicitHeight: Math.min(oldTask.implicitHeight, 80) + 16
            radius: Math.max(Ui.smallRadius, 8)
            color: Ui.sidebar
            border.color: Ui.line
            clip: true
            Text {
                id: oldTask
                x: 12; y: 8
                width: parent.width - 24
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: card.before ? card.before.task || "" : ""
                color: Ui.muted
                font.strikeout: true
                font.pixelSize: Ui.fontSmall + 1
            }
        }
        Rectangle {
            id: box
            Layout.fillWidth: true
            readonly property real textHeight: taskText.implicitHeight + 20
            readonly property real folded: 8 * 18 + 20
            readonly property bool tall: textHeight > folded
            readonly property real full: textHeight + (tall ? 36 : 0) // (room for the Fold pill)
            implicitHeight: card.expanded || !tall ? full : folded
            radius: Math.max(Ui.smallRadius, 8)
            color: Ui.sidebar
            border.color: Ui.line
            clip: true
            Behavior on implicitHeight { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } }
            TextEdit {
                id: taskText
                x: 12; y: 10
                width: parent.width - 24
                textFormat: TextEdit.PlainText // agent-written
                text: card.p.task || ""
                readOnly: true
                selectByMouse: true
                selectionColor: Ui.selection
                wrapMode: TextEdit.Wrap
                color: Ui.text
                font.pixelSize: Ui.fontSmall + 1
            }
            Rectangle {
                visible: box.tall && !card.expanded
                anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                anchors.margins: 1
                height: 50
                gradient: Gradient {
                    GradientStop { position: 0; color: Qt.rgba(Ui.sidebar.r, Ui.sidebar.g, Ui.sidebar.b, 0) }
                    GradientStop { position: 1; color: Ui.sidebar }
                }
            }
            Rectangle {
                visible: box.tall
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 8
                width: moreRow.implicitWidth + 20; height: 24; radius: 12
                color: moreHover.hovered ? Ui.selection : Ui.surface
                border.color: Ui.line
                Row {
                    id: moreRow
                    anchors.centerIn: parent
                    spacing: 5
                    Icon { name: card.expanded ? "chevron-up" : "chevron-down"; size: 12; color: Ui.muted; anchors.verticalCenter: parent.verticalCenter }
                    Text { textFormat: Text.PlainText; text: card.expanded ? qsTr("Fold") : qsTr("Show all"); color: Ui.text; font.pixelSize: Ui.fontSmall }
                }
                HoverHandler { id: moreHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: card.expanded = !card.expanded }
            }
        }
        Text {
            visible: (card.meta.reason || "") !== ""
            Layout.fillWidth: true
            textFormat: Text.PlainText // agent-written
            wrapMode: Text.Wrap
            text: qsTr("Why: %1").arg(card.meta.reason || "")
            color: Ui.muted
            font.pixelSize: Ui.fontSmall + 1
        }
        RowLayout {
            spacing: 6
            Icon { name: "info"; size: 13; color: Ui.muted }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: card.canPush ? qsTr("It will run on its own, without you present.")
                    : qsTr("It will run on its own, without you present. Push, pull requests and 'Ask' tools stay off: only you can allow them.")
                color: Ui.muted
                font.pixelSize: Ui.fontSmall
            }
        }
        Rectangle { // its runs may publish: the new instructions will too
            visible: card.canPush
            Layout.fillWidth: true
            implicitHeight: pushRow.implicitHeight + 14
            radius: Math.max(Ui.smallRadius, 8)
            color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.08)
            border.color: Qt.rgba(Ui.bad.r, Ui.bad.g, Ui.bad.b, 0.35)
            RowLayout {
                id: pushRow
                x: 10; y: 7
                width: parent.width - 20
                spacing: 7
                Icon { name: "triangle-alert"; size: 14; color: Ui.bad }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: card.canPR ? qsTr("This automation can push its branch and open pull requests: the new instructions will run with that.")
                        : qsTr("This automation can push its branch: the new instructions will run with that.")
                    color: Ui.strong
                    font.pixelSize: Ui.fontSmall + 1
                }
            }
        }
        RowLayout {
            visible: card.pending
            spacing: 8
            PrimaryButton { text: qsTr("Approve"); icon: "check"; onClicked: backend.answer(card.meta.id, "approve") }
            PrimaryButton { text: qsTr("Review in editor"); icon: "pencil"; quiet: true; onClicked: backend.reviewAutomation(card.meta) }
            PrimaryButton { text: qsTr("Decline"); quiet: true; flat: true; onClicked: backend.answer(card.meta.id, "deny") }
        }
        RowLayout { // resolved
            visible: !card.pending
            spacing: 6
            Icon {
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: 2
                readonly property bool good: card.status === "approved" && (card.outcome === "" || card.outcome === "saved")
                name: good ? "check" : card.outcome === "stale" || card.outcome === "failed" ? "circle-alert" : "x"
                size: 13
                color: good ? Ui.ok : card.outcome === "stale" || card.outcome === "failed" ? Ui.warn : Ui.muted
            }
            Text {
                Layout.fillWidth: true
                Layout.maximumWidth: Math.ceil(implicitWidth)
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: card.outcome === "replaced" ? qsTr("You saved your own version")
                    : card.outcome === "stale" ? qsTr("Not saved: it changed after the agent asked")
                    : card.outcome === "failed" ? qsTr("Approved, but not saved: %1").arg(card.meta.message || "")
                    : card.status === "approved" ? qsTr("Approved") : card.status === "declined" ? qsTr("Declined") : qsTr("Answered")
                color: card.status === "approved" && card.outcome !== "stale" && card.outcome !== "failed" ? Ui.ok : Ui.muted
                font.pixelSize: Ui.fontSmall + 1
            }
            PrimaryButton {
                readonly property string target: card.meta.automation_id || ""
                visible: target !== "" && card.outcome !== "stale" && card.status !== "declined" || card.outcome === "replaced"
                text: qsTr("Open automation")
                trailingIcon: "chevron-right"
                quiet: true; flat: true
                implicitHeight: 26
                onClicked: backend.openAutomation(target)
            }
            Item { Layout.fillWidth: true }
        }
    }
}
