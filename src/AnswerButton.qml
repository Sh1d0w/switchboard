import QtQuick

// A button that answers an inbox item: it spins while its answer is on the way, and the item's
// other buttons are off (Backend::sendAnswer).
PrimaryButton {
    id: ab
    property string itemId: ""
    property string answer: ""
    property bool ready: true // (off until what it approves was read)
    readonly property string onItsWay: backend.answering[itemId] || ""
    enabled: ready && (onItsWay === "" || onItsWay === answer)
    busy: onItsWay !== "" && onItsWay === answer
    onClicked: answer === "always" ? backend.approveAlways(itemId) : backend.answer(itemId, answer)
}
