import QtQuick

// Three soft bouncing dots: something is under way (the agent working, older history loading).
Row {
    id: pd
    property bool running: true
    property color color: Ui.accent
    spacing: 4
    Repeater {
        model: 3
        delegate: Rectangle {
            required property int index
            width: 6; height: 6; radius: height / 2
            color: pd.color
            opacity: 0.35
            SequentialAnimation on opacity {
                running: pd.running && pd.visible
                loops: Animation.Infinite
                PauseAnimation { duration: index * 160 }
                NumberAnimation { to: 1; duration: 320; easing.type: Easing.OutQuad }
                NumberAnimation { to: 0.35; duration: 420; easing.type: Easing.InQuad }
                PauseAnimation { duration: (2 - index) * 160 }
            }
            SequentialAnimation on y {
                running: pd.running && pd.visible
                loops: Animation.Infinite
                PauseAnimation { duration: index * 160 }
                NumberAnimation { to: -3; duration: 320; easing.type: Easing.OutQuad }
                NumberAnimation { to: 0; duration: 420; easing.type: Easing.InQuad }
                PauseAnimation { duration: (2 - index) * 160 }
            }
        }
    }
}
