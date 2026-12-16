import QtQuick
import QtQuick.Controls

ProgressBar {
    id: bar
    padding: 0
    background: Rectangle { implicitHeight: 8; implicitWidth: 180; radius: 4; color: "#15191f" }
    contentItem: Item {
        Rectangle {
            height: parent.height
            width: parent.width * bar.visualPosition
            radius: 4
            color: "#479cff"
        }
    }
}
