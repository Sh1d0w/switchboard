import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// What covers the window until the person may use the server (backend.gate): claiming a
// new server, signing in, an admin's second factor (before anything else), and after a
// restore, who may sign in. Nothing behind it has loaded.
Rectangle {
    id: gate
    color: Ui.bg
    visible: opacity > 0
    opacity: backend.setupDone && backend.gate !== "" ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: Ui.slow; easing.type: Easing.InOutCubic } }
    // (taps and the wheel stop here: nothing behind it acts)
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: (w) => w.accepted = true }

    Flickable {
        anchors.fill: parent
        contentHeight: Math.max(height, col.implicitHeight + 120)
        boundsBehavior: Flickable.StopAtBounds
        ColumnLayout {
            id: col
            width: Math.min(backend.gate === "totp" || backend.gate === "review" ? 620 : 440, parent.width - 64)
            anchors.horizontalCenter: parent.horizontalCenter
            y: Math.max(60, (gate.height - implicitHeight) / 2 - 20)
            spacing: 14

            Rectangle { // the app's mark
                width: 44; height: 44
                radius: Math.max(Ui.radius, 10)
                color: Ui.accent
                Icon { anchors.centerIn: parent; name: backend.gate === "totp" ? "shield-check" : backend.gate === "review" ? "users" : "arrow-left-right"; size: 24; color: Ui.accentText }
            }
            Loader {
                Layout.fillWidth: true
                Layout.topMargin: 6
                // (made again for each screen: nothing typed is kept from one to the next)
                sourceComponent: gate.opacity === 0 ? null : ({ claim: claimForm, signin: signInForm, totp: totpForm, review: reviewForm })[backend.gate] || null
            }
            RowLayout { // where this is, and the way out
                Layout.fillWidth: true
                Layout.topMargin: 18
                spacing: 8
                Icon { name: backend.remoteServer ? "server" : "laptop"; size: 13; color: Ui.muted }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: backend.serverUrl
                    color: Ui.muted; font.pixelSize: Ui.fontSmall; font.family: Ui.mono; elide: Text.ElideMiddle
                }
                Text {
                    textFormat: Text.PlainText
                    text: backend.gate === "totp" || backend.gate === "review" ? qsTr("Sign out") : qsTr("Use another server")
                    color: oHover.hovered ? Ui.strong : Ui.link
                    font.pixelSize: Ui.fontSmall + 1
                    HoverHandler { id: oHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: backend.gate === "totp" || backend.gate === "review" ? backend.signOut() : backend.chooseServer() }
                }
            }
        }
    }

    Component { id: claimForm; ClaimForm {} }
    Component { id: signInForm; SignInForm {} }
    Component { id: reviewForm; RestoreReview {} }
    Component {
        id: totpForm
        ColumnLayout {
            spacing: 10
            Text { textFormat: Text.PlainText; text: qsTr("Set up a second factor"); color: Ui.strong; font.pixelSize: 24; font.weight: Font.DemiBold }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                Layout.bottomMargin: 10
                text: qsTr("Admins sign in with a code from an authenticator app as well as their password, so a stolen password alone can't run this server. Set it up now: it takes a minute.")
                color: Ui.muted; font.pixelSize: Ui.fontBody + 1; wrapMode: Text.Wrap
            }
            TotpSetup {
                Layout.fillWidth: true
                onDone: backend.accountDone()
                Component.onCompleted: start()
            }
        }
    }
}
