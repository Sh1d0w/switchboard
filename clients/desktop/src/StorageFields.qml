import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Where backups are: an S3-compatible bucket (AWS S3, Cloudflare R2, Backblaze B2, MinIO,
// Wasabi…). Used to set backups up and to find them when restoring. The secret is sent to
// the server once and never shown again (empty keeps the saved one).
ColumnLayout {
    id: sf
    spacing: 6
    property bool secretSaved: false // a secret is saved: empty keeps it
    signal submitted()

    function value() {
        return { endpoint: endpoint.text.trim(), region: region.text.trim(), bucket: bucket.text.trim(), prefix: prefix.text.trim(),
                 access_key: access.text.trim(), secret_key: secret.text, path_style: pathStyle.checked }
    }
    function load(s) { // saved settings (no secret)
        endpoint.text = s.endpoint || ""; region.text = s.region && s.region !== "us-east-1" ? s.region : ""
        bucket.text = s.bucket || ""; prefix.text = (s.prefix || "").replace(/\/$/, "")
        access.text = s.access_key || ""; secret.text = ""; pathStyle.checked = !!s.path_style
    }
    readonly property bool complete: endpoint.text.trim() !== "" && bucket.text.trim() !== "" && access.text.trim() !== "" && (secret.text !== "" || secretSaved)

    GridLayout {
        Layout.fillWidth: true
        columns: 2
        columnSpacing: 10
        rowSpacing: 2
        FieldLabel { text: qsTr("Endpoint") }
        FieldLabel { text: qsTr("Region") }
        Field { id: endpoint; objectName: sf.objectName + "Endpoint"; Layout.fillWidth: true; placeholderText: "https://s3.eu-central-1.amazonaws.com"; onAccepted: sf.submitted() }
        Field { id: region; objectName: sf.objectName + "Region"; Layout.preferredWidth: 150; placeholderText: "us-east-1"; onAccepted: sf.submitted() }
        FieldLabel { text: qsTr("Bucket") }
        FieldLabel { text: qsTr("Folder (optional)") }
        Field { id: bucket; objectName: sf.objectName + "Bucket"; Layout.fillWidth: true; placeholderText: qsTr("my-switchboard-backups"); onAccepted: sf.submitted() }
        Field { id: prefix; objectName: sf.objectName + "Prefix"; Layout.preferredWidth: 150; placeholderText: "switchboard"; onAccepted: sf.submitted() }
        FieldLabel { text: qsTr("Access key") }
        FieldLabel { text: qsTr("Secret") }
        Field { id: access; objectName: sf.objectName + "Access"; Layout.fillWidth: true; placeholderText: qsTr("Access key ID"); onAccepted: sf.submitted() }
        Field {
            id: secret
            objectName: sf.objectName + "Secret"
            Layout.preferredWidth: 150
            echoMode: TextInput.Password
            placeholderText: sf.secretSaved ? qsTr("(unchanged)") : qsTr("Secret key")
            onAccepted: sf.submitted()
        }
    }
    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 2
        spacing: 8
        Switch { id: pathStyle; padding: 0 }
        Column {
            Layout.fillWidth: true
            spacing: 1
            Text { textFormat: Text.PlainText; text: qsTr("Path-style addresses"); color: Ui.text; font.pixelSize: Ui.fontBody }
            Text {
                textFormat: Text.PlainText
                width: parent.width
                text: qsTr("On for MinIO and most self-hosted storage; off for AWS, R2, B2 and Wasabi.")
                color: Ui.muted; font.pixelSize: Ui.fontSmall + 1; wrapMode: Text.Wrap
            }
        }
    }
}
