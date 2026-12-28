import QtQuick

// What waits its turn slowly dims and comes back: SlowFade on opacity { running: … }
SequentialAnimation {
    loops: Animation.Infinite
    NumberAnimation { to: 0.45; duration: 1600; easing.type: Easing.InOutQuad }
    NumberAnimation { to: 1; duration: 1600; easing.type: Easing.InOutQuad }
}
