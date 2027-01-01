import QtQuick
import QtQuick.Controls

// What of a design canvas to copy or save, and as what: a section, the artboard in view or all
// of it; on the clipboard, as a PNG or as a PDF. (A section has no PDF, all of it no picture.)
Popup {
    id: menu
    property var board: null     // the artboard in view: { id, name, file } (null: the page hasn't said)
    property var boards: []      // all of them
    property var sections: []    // the artboard's sections; none: an older server's page can't draw one
    property string section: ""  // the id of the one picked
    property string scope: "board" // section | board | canvas
    property bool brand: false
    readonly property var what: scope === "section" ? sections.find(s => s.id === section) || null : board
    signal copyRequested()
    signal pngRequested()
    signal pdfRequested()

    width: 320
    padding: 6
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
    focus: true // (Esc reaches it at once)
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
        NumberAnimation { property: "scale"; from: 0.95; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
    background: Glass {}

    component Choice: PickedRow {
        id: choice
        property string icon: ""
        property string label: ""
        property string said: label // what a screen reader says
        property string lead: ""    // a section's number, before its label
        signal chosen()
        width: menu.availableWidth
        height: 32
        lit: hover.hovered
        Accessible.role: Accessible.MenuItem
        Accessible.name: said
        Accessible.onPressAction: chosen()
        HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
        TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: choice.chosen() }
        KeyPress { onPressed: choice.chosen() }
        Row {
            anchors.verticalCenter: parent.verticalCenter
            x: 10
            width: parent.width - 20
            spacing: 10
            Icon { name: choice.icon || "check"; opacity: choice.icon ? 1 : 0; size: 14; color: Ui.mutedOn(choice.lit); anchors.verticalCenter: parent.verticalCenter }
            Text {
                visible: choice.lead !== ""
                width: 30
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: choice.lead
                color: Ui.mutedOn(choice.lit)
                font.pixelSize: Ui.fontSmall
                font.family: Ui.mono
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 24 - (choice.lead ? 40 : 0)
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: choice.label
                color: Ui.strong
                font.pixelSize: Ui.fontBody
            }
        }
    }
    component Line: Item {
        width: menu.availableWidth
        height: 9
        Rectangle { anchors.centerIn: parent; width: parent.width; height: 1; color: Ui.line }
    }
    function choose(request) {
        close()
        request()
    }

    contentItem: Column {
        spacing: 2
        Segmented {
            objectName: "canvasImageScope"
            width: menu.availableWidth
            visible: options.length > 1
            options: (menu.sections.length ? [{ key: "section", label: qsTr("Section") }] : [])
                .concat([{ key: "board", label: qsTr("Artboard") }])
                .concat(menu.boards.length > 1 ? [{ key: "canvas", label: qsTr("Whole canvas") }] : [])
            current: menu.scope
            onPicked: (key) => menu.scope = key
        }
        Text {
            objectName: "canvasImageWhat"
            visible: menu.scope !== "section" && text !== ""
            width: menu.availableWidth
            leftPadding: 10
            rightPadding: 10
            topPadding: 8
            bottomPadding: 6
            elide: Text.ElideRight
            textFormat: Text.PlainText
            text: menu.scope === "canvas" ? qsTr("%n artboard(s), a page each", "", menu.boards.length) : menu.board ? menu.board.name : ""
            color: Ui.muted
            font.pixelSize: Ui.fontSmall
        }
        ListView {
            id: list
            objectName: "canvasImageSections"
            visible: menu.scope === "section"
            width: menu.availableWidth
            height: Math.min(contentHeight, 32 * 6.5) // (half a row: there's more below)
            topMargin: 4
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: menu.sections
            currentIndex: menu.sections.findIndex(s => s.id === menu.section)
            onVisibleChanged: if (visible) positionViewAtIndex(Math.max(0, currentIndex), ListView.Center)
            ScrollBar.vertical: ScrollBar {}
            delegate: Choice {
                required property var modelData
                objectName: "canvasImageSection"
                icon: menu.section === modelData.id ? "check" : ""
                lead: modelData.id
                label: modelData.label
                said: modelData.name
                Accessible.checkable: true
                Accessible.checked: menu.section === modelData.id
                onChosen: menu.section = modelData.id
            }
        }
        Line {}
        Choice {
            objectName: "canvasImageCopy"
            visible: menu.scope !== "canvas"
            icon: "copy"
            label: qsTr("Copy as an image")
            onChosen: menu.choose(menu.copyRequested)
        }
        Choice {
            objectName: "canvasImagePng"
            visible: menu.scope !== "canvas"
            icon: "image"
            label: qsTr("Save as PNG")
            onChosen: menu.choose(menu.pngRequested)
        }
        Choice {
            objectName: "canvasImagePdf"
            visible: menu.scope !== "section"
            icon: "file-text"
            label: qsTr("Save as PDF")
            onChosen: menu.choose(menu.pdfRequested)
        }
        Line {}
        Item {
            width: menu.availableWidth
            height: 32
            Text {
                x: 10
                width: parent.width - mark.width - 30
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: qsTr("With the Switchboard mark")
                color: Ui.strong
                font.pixelSize: Ui.fontBody
            }
            MiniSwitch {
                id: mark
                objectName: "canvasImageBrand"
                small: true
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                label: qsTr("With the Switchboard mark")
                checked: menu.brand
                onToggled: (on) => menu.brand = on
            }
        }
    }
}
