import QtQuick
import Switchboard

// A project's page: Work or Chat. Work's dot says something there is new.
Segmented {
    objectName: "projectTabs"
    cellMin: 75
    options: [{ key: "work", label: qsTr("Work"), dot: backend.work.counts ? backend.work.counts.new > 0 : false }, { key: "chat", label: qsTr("Chat") }]
}
