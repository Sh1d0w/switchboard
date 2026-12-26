import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Switchboard
import "qrc:/"

// The app's components with their states, drawn from the real ones so the page can't drift from
// them (componentsPage in switchboard_tests.cpp; with SB_SHOTS it saves a picture for each theme).
ApplicationWindow {
    id: win
    width: 1440
    height: 880
    visible: true
    color: Ui.bg
    Material.theme: Material.Dark
    Material.accent: theme.accent
    Material.background: Ui.raised
    Material.foreground: Ui.strong
    Material.roundedScale: Ui.cardCorner
    font.pixelSize: Ui.fontBody

    component Part: Rectangle {
        id: part
        property string title
        default property alias content: col.data
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.alignment: Qt.AlignTop
        implicitHeight: col.implicitHeight + 40
        radius: Ui.cardCorner
        color: Ui.surface
        border.color: Ui.line
        ColumnLayout {
            id: col
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 20 }
            spacing: 12
            Text { text: part.title; color: Ui.strong; font.pixelSize: Ui.fontTitle; font.weight: Font.DemiBold }
        }
    }
    component Note: Text { color: Ui.muted; font.pixelSize: Ui.fontSmall }
    component Line: RowLayout { spacing: 12; Layout.fillWidth: true }

    GridLayout {
        anchors.fill: parent
        anchors.margins: 24
        columns: 3
        uniformCellWidths: true
        rowSpacing: 16
        columnSpacing: 16

        Part {
            title: "Colours"
            GridLayout {
                columns: 4
                rowSpacing: 12
                columnSpacing: 12
                Repeater {
                    model: [["Content", Ui.bg, "what you read"], ["Card", Ui.surface, "one step up"], ["Float", Ui.raised, "menus, dialogs"], ["Selected", Ui.selection, "the current row"],
                            ["Accent", Ui.accent, "your next action"], ["Needs you", Ui.bad, "waiting, failed"], ["Done", Ui.ok, "ready, passed"], ["Careful", Ui.warn, "running, late"]]
                    ColumnLayout {
                        required property var modelData
                        spacing: 4
                        Rectangle { Layout.fillWidth: true; implicitWidth: 90; implicitHeight: 40; radius: Ui.rowCorner; color: parent.modelData[1]; border.color: Ui.line }
                        Text { text: parent.modelData[0]; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.Medium }
                        Note { text: parent.modelData[2] }
                    }
                }
            }
        }
        Part {
            title: "Type"
            Text { text: "Autumn storefront 22"; color: Ui.strong; font.pixelSize: Ui.fontHead; font.weight: Font.DemiBold }
            Text { text: "Ready to merge 17"; color: Ui.strong; font.pixelSize: Ui.fontTitle; font.weight: Font.DemiBold }
            Text { text: "New hero and four product tiles, checked on a phone 15"; color: Ui.text; font.pixelSize: Ui.fontLarge }
            Text { text: "Checkout is down from 1.8 s to 240 ms 13"; color: Ui.text; font.pixelSize: Ui.fontBody }
            Note { text: "storefront #216, checks pass, 8 files 12" }
            Text { text: "go test ./internal/cart -run Coupon"; color: Ui.text; font.pixelSize: Ui.fontBody; font.family: Ui.mono }
            Line {
                Repeater {
                    model: [["Needs you", Ui.bad], ["Done", Ui.ok], ["Careful", Ui.warn], ["Link", Ui.link], ["Agents", Ui.agent], ["Accent", Ui.accentInk]]
                    Text { required property var modelData; text: modelData[0]; color: modelData[1]; font.pixelSize: Ui.fontBody }
                }
            }
        }
        Part {
            title: "Corners"
            Line {
                Repeater {
                    model: [["Thumbnail 6", Ui.thumbCorner], ["Row 8", Ui.rowCorner], ["Card 14", Ui.cardCorner], ["Dialog 16", Ui.windowCorner], ["Capsule", 32]]
                    ColumnLayout {
                        required property var modelData
                        Rectangle { implicitWidth: 68; implicitHeight: 64; radius: parent.modelData[1]; color: Ui.raised; border.color: Ui.line }
                        Note { text: parent.modelData[0] }
                    }
                }
            }
            Line {
                IconTile { icon: "git-pull-request"; tint: Ui.ok }
                IconTile { icon: "server"; tint: Ui.accent; status: Ui.ok }
                Rectangle { implicitWidth: 60; implicitHeight: 40; radius: Ui.thumbCorner; color: Ui.accentSoft; Icon { anchors.centerIn: parent; name: "image"; size: 18; color: Ui.accentInk } }
                KeyCap { text: "Ctrl+E" }
                KeyCap { text: "Esc" }
            }
        }
        Part {
            title: "Buttons and tabs"
            Line {
                PrimaryButton { text: "Review and merge" }
                PrimaryButton { text: "Open chat"; quiet: true; icon: "message-square" }
                PrimaryButton { text: "Later"; quiet: true; flat: true }
            }
            Line {
                PrimaryButton { text: "Delete"; tone: Ui.bad }
                PrimaryButton { text: "Discard"; tone: Ui.bad; quiet: true }
                PrimaryButton { text: "Not yet"; enabled: false }
                PrimaryButton { text: "Saving"; busy: true }
            }
            Line {
                Segmented { options: [{ key: "work", label: "Work" }, { key: "chat", label: "Chat" }]; current: "work" }
                IconButton { icon: "layers"; tip: "Artifacts" }
                IconButton { icon: "ellipsis"; tip: "More"; active: true }
                CloseButton {}
                DockChip { parts: [{ icon: "git-compare" }, { text: "+42", kind: "plus" }, { text: "-7", kind: "minus" }] }
            }
        }
        Part {
            title: "Fields and switches"
            Field { Layout.fillWidth: true; placeholderText: "Search artifacts" }
            Field { objectName: "focusField"; Layout.fillWidth: true; text: "Autumn storefront homepage" }
            Line {
                Select { Layout.fillWidth: true; model: ["Older than 90 days", "Older than 30 days", "All of them"] }
                MiniSwitch { checked: true }
                MiniSwitch {}
                MiniSwitch { checked: true; enabled: false }
            }
            Note { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "Small print stays readable on every ground, whatever the theme calls its muted colour." }
        }
        Part {
            title: "States"
            Line {
                StatusPill { status: "running"; compact: true }
                StatusPill { status: "idle"; agentState: "needs"; compact: true }
                StatusPill { status: "done"; compact: true }
                StatusPill { status: "error"; compact: true }
            }
            Line {
                Tag { text: "Draft" }
                Tag { text: "Reviewer"; tone: Ui.agent }
                Tag { text: "Failing"; tone: Ui.bad }
                Chip { text: "2 new"; tint: Ui.accent; ink: Ui.accentInk; filled: true }
                Chip { text: "needs a sign-in"; tint: Ui.warn; icon: "log-in" }
            }
            Meter { Layout.fillWidth: true; share: 0.6 }
            ProgressLine { Layout.fillWidth: true }
            ErrorBanner { Layout.fillWidth: true; text: "The server didn't answer. Trying again in 5 seconds." }
        }
        Part {
            Layout.columnSpan: 3
            Layout.preferredHeight: 250
            title: "Menus and dialogs"
            Repeater { // (rows for the glass to blur)
                model: ["Fix the coupon field on Safari", "Autumn storefront homepage", "Checkout regression tests", "Speed up the checkout API"]
                Line {
                    required property string modelData
                    required property int index
                    IconTile { size: 26; icon: ["circle-help", "git-merge", "circle-check", "git-pull-request"][parent.index]; tint: [Ui.bad, Ui.agent, Ui.ok, Ui.accent][parent.index] }
                    Text { Layout.fillWidth: true; text: parent.modelData; color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.Medium }
                    Note { text: ["4 min", "12 min", "2 of 4", "2 requests"][parent.index] }
                }
            }
        }
    }
    Popup {
        objectName: "menu"
        parent: Overlay.overlay
        x: 1070; y: win.height - 262
        width: 270
        padding: 6
        visible: true
        closePolicy: Popup.NoAutoClose
        background: Glass { objectName: "menuGlass" }
        contentItem: Column {
            Repeater {
                model: [["git-pull-request", "Pull requests"], ["layers", "Artifacts"], ["book-open", "Memory"], ["wand-sparkles", "Skills"], ["settings", "Project settings…"]]
                Rectangle {
                    required property var modelData
                    required property int index
                    width: 258; height: 32; radius: Ui.rowCorner
                    color: index === 1 ? Ui.lit : "transparent"
                    Icon { x: 10; anchors.verticalCenter: parent.verticalCenter; name: parent.modelData[0]; size: 14; color: Ui.muted }
                    Text { x: 34; anchors.verticalCenter: parent.verticalCenter; text: parent.modelData[1]; color: Ui.strong; font.pixelSize: Ui.fontBody }
                }
            }
        }
    }
    Popup {
        parent: Overlay.overlay
        x: 420; y: win.height - 252
        width: 440
        padding: 20
        visible: true
        closePolicy: Popup.NoAutoClose
        background: Glass { radius: Ui.windowCorner }
        contentItem: ColumnLayout {
            spacing: 8
            Text { text: "Delete 34 archived chats?"; color: Ui.strong; font.pixelSize: Ui.fontLarge; font.weight: Font.Bold }
            Text { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "Their transcripts and branches go for good. Merged work and pull requests stay."; color: Ui.text; font.pixelSize: Ui.fontBody }
            Note { text: "Two chats that still hold work are kept" }
            RowLayout {
                Layout.topMargin: 8
                Layout.alignment: Qt.AlignRight
                PrimaryButton { text: "Cancel"; quiet: true }
                PrimaryButton { text: "Delete 34 chats"; tone: Ui.bad }
            }
        }
    }
}
