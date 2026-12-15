import QtQuick
import QtQuick.Controls

ListView {
    id: list
    clip: true
    interactive: false
    boundsBehavior: Flickable.StopAtBounds
    currentIndex: -1
    ScrollBar.vertical: ScrollBar {}
    function scrollTo(y) {
        contentY = Math.max(originY, Math.min(originY + Math.max(0, contentHeight - height), y))
    }
    function clampScroll() {
        if (contentHeight >= 0) scrollTo(contentY)
    }
    onOriginYChanged: Qt.callLater(clampScroll)
    onHeightChanged: Qt.callLater(clampScroll)
    onContentHeightChanged: Qt.callLater(clampScroll)
    WheelHandler {
        target: null
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: event => {
            list.cancelFlick()
            list.scrollTo(list.contentY - (event.pixelDelta.y || event.angleDelta.y / 3))
            event.accepted = true
        }
    }
}
