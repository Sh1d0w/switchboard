import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A month to pick a day from (days before today are out, unless allowPast). Arrow keys move
// the day, Page Up/Down the month, Enter picks.
Popup {
    id: cal
    property int year: 2026
    property int month: 1 // 1-12
    property int day: 1
    property bool allowPast: false // (a schedule looks ahead; an export looks back)
    signal picked(int year, int month, int day)
    property int shownYear: year
    property int shownMonth: month - 1 // 0-11, as MonthGrid has it
    property date cursor: new Date(year, month - 1, day)
    readonly property date today: { const t = new Date(); return new Date(t.getFullYear(), t.getMonth(), t.getDate()) }
    width: 280
    padding: 12
    modal: false
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
    onAboutToShow: { shownYear = year; shownMonth = month - 1; cursor = new Date(year, month - 1, day) }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.fast }
        NumberAnimation { property: "scale"; from: 0.96; to: 1; duration: Ui.normal; easing.type: Easing.OutCubic }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Ui.fast } }
    background: Rectangle { color: Ui.raised; radius: Math.max(Ui.radius, 8); border.color: Ui.line }

    function shift(months) {
        const d = new Date(shownYear, shownMonth + months, 1)
        shownYear = d.getFullYear(); shownMonth = d.getMonth()
    }
    function move(days) {
        const d = new Date(cursor.getFullYear(), cursor.getMonth(), cursor.getDate() + days)
        if (!allowPast && d < today) return
        cursor = d
        shownYear = d.getFullYear(); shownMonth = d.getMonth()
    }
    function pick(d) {
        if (!allowPast && d < today) return
        picked(d.getFullYear(), d.getMonth() + 1, d.getDate())
        close()
    }

    contentItem: ColumnLayout {
        spacing: 6
        focus: true
        Keys.onLeftPressed: cal.move(-1)
        Keys.onRightPressed: cal.move(1)
        Keys.onUpPressed: cal.move(-7)
        Keys.onDownPressed: cal.move(7)
        Keys.onPressed: (e) => {
            if (e.key === Qt.Key_PageUp) { cal.shift(-1); e.accepted = true }
            else if (e.key === Qt.Key_PageDown) { cal.shift(1); e.accepted = true }
        }
        Keys.onReturnPressed: cal.pick(cal.cursor)
        Keys.onEnterPressed: cal.pick(cal.cursor)
        RowLayout {
            Layout.fillWidth: true
            IconButton {
                icon: "chevron-left"
                tip: qsTr("Previous month"); keys: "Page Up"
                enabled: cal.allowPast || new Date(cal.shownYear, cal.shownMonth, 1) > cal.today
                opacity: enabled ? 1 : 0.35
                onClicked: cal.shift(-1)
            }
            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                textFormat: Text.PlainText
                text: Qt.locale().standaloneMonthName(cal.shownMonth) + " " + cal.shownYear
                color: Ui.strong
                font.pixelSize: Ui.fontBody
                font.weight: Font.DemiBold
            }
            IconButton { icon: "chevron-right"; tip: qsTr("Next month"); keys: "Page Down"; onClicked: cal.shift(1) }
        }
        DayOfWeekRow {
            Layout.fillWidth: true
            locale: Qt.locale()
            delegate: Text {
                required property string shortName
                textFormat: Text.PlainText
                text: shortName.slice(0, 2)
                horizontalAlignment: Text.AlignHCenter
                color: Ui.secondary
                font.pixelSize: Ui.fontSmall
            }
        }
        MonthGrid {
            id: grid
            Layout.fillWidth: true
            // (six weeks of 30 px days: MonthGrid sizes its days from its own height, so it
            // has none to give the layout)
            Layout.preferredHeight: 6 * 30 + 5 * spacing
            month: cal.shownMonth
            year: cal.shownYear
            locale: Qt.locale()
            spacing: 2
            delegate: Rectangle {
                id: dayCell
                required property var model
                readonly property bool past: !cal.allowPast && model.date < cal.today
                readonly property bool chosen: model.date.getFullYear() === cal.year && model.date.getMonth() === cal.month - 1 && model.date.getDate() === cal.day
                readonly property bool atCursor: model.date.getTime() === cal.cursor.getTime()
                implicitHeight: 30
                radius: Math.max(Ui.smallRadius, 6)
                color: chosen ? Ui.accent : dHover.hovered && !past ? Ui.selection : "transparent"
                border.color: atCursor && !chosen ? Ui.accent : model.today ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.5) : "transparent"
                opacity: model.month === cal.shownMonth ? (past ? 0.3 : 1) : (past ? 0.15 : 0.45)
                Behavior on color { ColorAnimation { duration: Ui.fast } }
                Text {
                    anchors.centerIn: parent
                    textFormat: Text.PlainText
                    text: dayCell.model.day
                    color: dayCell.chosen ? Ui.accentText : Ui.strong
                    font.pixelSize: Ui.fontSmall + 1
                    font.weight: dayCell.chosen ? Font.DemiBold : Font.Normal
                }
                HoverHandler { id: dHover; cursorShape: dayCell.past ? Qt.ArrowCursor : Qt.PointingHandCursor }
                TapHandler { enabled: !dayCell.past; onTapped: cal.pick(dayCell.model.date) }
            }
        }
    }
}
