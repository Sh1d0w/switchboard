import QtQuick

// How a pull or merge request stands, as chips: its state, then (while it's open and
// Switchboard has looked at it) checks, conflicts, changes requested, and the reviews so far.
// The request's card in the chat and its row in the Pull requests panel both show it.
//   PrStatusChips { pr: { state: "open", draft: true, checks: "failing", conflict: true, checked: 1764… } }
Flow {
    id: ps
    property var pr: ({})
    property bool showState: true
    property double now: 0 // > 0: also when Switchboard last looked ("checked 3 min ago")
    readonly property string prState: pr.state || "open"
    readonly property bool open: prState === "open"
    // the watcher has looked at it (before that its checks read "unknown" by default)
    readonly property bool watched: (pr.checked || 0) > 0 || !!pr.watched
    readonly property var look: Ui.prLook(prState, !!pr.draft)
    readonly property var checks: Ui.checksLook(pr.checks || "unknown")
    // on a light background the tints' own colours read too pale as text: a shade darker
    readonly property bool light: Ui.bg.hslLightness > 0.5
    function ink(tint, filled) { return light ? Qt.darker(tint, 1.3) : filled ? Qt.lighter(tint, 1.15) : tint }
    spacing: 6

    function ago(ms) {
        const s = (ps.now - ms) / 1000
        if (s < 45) return qsTr("checked just now")
        if (s < 3600) return qsTr("checked %1 min ago").arg(Math.max(1, Math.round(s / 60)))
        if (s < 86400) return qsTr("checked %1 h ago").arg(Math.round(s / 3600))
        return qsTr("checked %1").arg(new Date(ms).toLocaleDateString(Qt.locale(), Locale.ShortFormat))
    }

    Chip {
        objectName: "prState"
        visible: ps.showState
        filled: true
        icon: ps.look.icon
        text: ps.look.text
        tint: ps.look.tint
        ink: ps.ink(tint, true)
    }
    Chip {
        objectName: "prChecks"
        visible: ps.open && ps.watched
        icon: ps.checks.icon
        text: ps.checks.text
        tint: ps.checks.tint
        ink: ps.ink(tint, false)
        tip: (ps.pr.checks || "unknown") !== "unknown" ? ""
           : ps.pr.kind === "merge_request" ? qsTr("Switchboard can't read this request's pipeline.")
           : qsTr("Switchboard can't read this request's checks: the GitHub App needs the Checks and Commit statuses read permissions (GitHub → Settings → Developer settings → GitHub Apps → Permissions & events).")
    }
    Chip {
        objectName: "prConflict"
        visible: ps.open && !!ps.pr.conflict
        icon: "triangle-alert"
        text: qsTr("Conflicts")
        tint: Ui.bad
        ink: ps.ink(tint, false)
        tip: qsTr("The branch conflicts with %1: the helper is asked to merge it in.").arg(ps.pr.base || qsTr("its target"))
    }
    Chip {
        objectName: "prChanges"
        visible: ps.open && !!ps.pr.changes_requested
        icon: "message-square-diff"
        text: qsTr("Changes requested")
        tint: Ui.warn
        ink: ps.ink(tint, false)
    }
    Chip {
        objectName: "prReviews"
        visible: (ps.pr.reviews || 0) > 0
        icon: "messages-square"
        text: ps.pr.reviews === 1 ? qsTr("1 review") : qsTr("%1 reviews").arg(ps.pr.reviews)
        tint: Ui.muted
        ink: ps.ink(tint, false)
        tip: qsTr("Reviews and review comments so far")
    }
    Row {
        visible: ps.now > 0 && ps.open
        height: 20
        spacing: 4
        Icon { anchors.verticalCenter: parent.verticalCenter; name: "clock"; size: 12; color: Ui.muted }
        Text {
            objectName: "prChecked"
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: (ps.pr.checked || 0) > 0 ? ps.ago(ps.pr.checked) : qsTr("not checked yet")
            color: ps.light ? Qt.darker(Ui.muted, 1.3) : Ui.muted
            font.pixelSize: Ui.fontSmall
        }
    }
}
