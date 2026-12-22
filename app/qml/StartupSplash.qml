import QtQuick
import QtQuick.Layouts
import "Theme.js" as Theme

Window {
    id: splash
    title: "Worldbench"
    flags: Qt.SplashScreen | Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus
    color: "#1c2027"
    width: 794; height: 432
    x: Math.round(Screen.virtualX + (Screen.width - width) / 2)
    y: Math.round(Screen.virtualY + (Screen.height - height) / 2)
    property int stage: 0
    readonly property var steps: [qsTr("初始化编辑器与资产库"), qsTr("加载工作区与工具"), qsTr("准备项目与场景")]
    Image {
        anchors.right: parent.right
        width: 466; height: parent.height
        source: "qrc:/landscape.png"
        fillMode: Image.PreserveAspectCrop
        clip: true
    }
    ColumnLayout {
        x: 34; y: 36; width: 260; height: parent.height - 72
        spacing: 8
        Image { source: "qrc:/worldbench.png"; Layout.preferredWidth: 72; Layout.preferredHeight: 72; mipmap: true }
        Text { text: "Worldbench"; color: "#f2f6ff"; font.pixelSize: 36; font.weight: Font.DemiBold }
        Text { text: "DanielFQZ   /   " + Qt.application.version; color: "#a7b5c9"; font.pixelSize: 14 }
        Item { Layout.fillHeight: true }
        Repeater {
            model: splash.steps
            Text {
                required property int index
                required property string modelData
                visible: index <= splash.stage
                text: (index === splash.stage ? "›   " : "✓   ") + modelData + (index === splash.stage ? "…" : "")
                color: index === splash.stage ? "#acd1ff" : "#8999b0"
                font.pixelSize: 13
            }
        }
        Rectangle {
            Layout.topMargin: 12; Layout.fillWidth: true; implicitHeight: 3; color: "#384353"
            Rectangle { height: parent.height; width: parent.width * (splash.stage + 1) / splash.steps.length; color: Theme.accent }
        }
    }
}
