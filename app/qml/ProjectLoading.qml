import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Theme.js" as Theme

Popup {
    id: loading
    objectName: "projectLoading"
    anchors.centerIn: parent
    width: 560
    height: 330
    modal: true
    focus: true
    closePolicy: Popup.NoAutoClose
    padding: 24
    background: Rectangle { color: Theme.panel; border.color: Theme.border; radius: 5 }
    Overlay.modal: Rectangle { color: "#ee161616" }

    property string project
    property string stage
    property int progress: 0
    property bool restoring: false
    property bool reading: false
    signal enterScene()

    function advance(percent, message) {
        progress = Math.max(progress, percent)
        if (message && message !== stage) {
            stage = message
            log.append(Qt.formatTime(new Date(), "hh:mm:ss") + "    " + message)
            log.cursorPosition = log.length
        }
    }
    function begin(name) {
        project = name
        progress = 0
        stage = ""
        log.clear()
        reading = true
        restoring = false
        open()
        advance(5, qsTr("读取工程文件与场景数据"))
    }
    Connections {
        target: editor
        function onProjectStage(percent, message) {
            if (loading.reading) loading.advance(percent, message)
        }
        function onProjectReadFinished(success) {
            if (!loading.reading) return
            loading.reading = false
            if (!success) {
                loading.close()
                return
            }
            loading.enterScene()
            if (!loading.restoring) loading.advance(75, qsTr("构建场景网格"))
            monitor.start()
        }
        function onAssetProgressChanged() {
            if (!loading.visible || !loading.restoring) return
            loading.advance(45 + Math.floor(editor.assetProgress * 0.3), editor.assetStage)
        }
        function onResourceLoadFinished(success) {
            if (!loading.restoring) return
            loading.restoring = false
            loading.advance(75, success ? qsTr("构建场景网格") : qsTr("使用内置材质构建场景"))
        }
    }
    Timer {
        id: monitor
        interval: 40
        repeat: true
        onTriggered: {
            if (loading.restoring || editor.assetBusy) return
            if (editor.projectFrameReady()) {
                stop()
                loading.advance(100, qsTr("场景就绪"))
                loading.close()
            } else if (editor.meshBusy) {
                loading.advance(75 + Math.floor(editor.projectMeshProgress() * 0.23), qsTr("构建场景网格"))
            } else {
                loading.advance(99, qsTr("准备场景画面"))
            }
        }
    }
    ColumnLayout {
        anchors.fill: parent
        spacing: 14
        Label {
            Layout.fillWidth: true
            text: qsTr("正在打开  ") + loading.project
            textFormat: Text.PlainText
            font.pixelSize: 19
            font.bold: true
            color: Theme.text
            elide: Text.ElideMiddle
        }
        RowLayout {
            Label { Layout.fillWidth: true; text: loading.stage; color: Theme.secondary; elide: Text.ElideRight }
            Label { text: loading.progress + "%"; color: Theme.accent }
            WorkbenchButton {
                visible: loading.reading && loading.project.startsWith(qsTr("导入 Minecraft · "))
                text:qsTr("取消");onClicked:editor.cancelMinecraftImport()
            }
        }
        BlueProgressBar { Layout.fillWidth: true; to: 100; value: loading.progress }
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: Theme.field
            radius: 3
            WorkbenchScrollView {
                anchors.fill: parent
                clip: true
                TextArea {
                    id: log
                    objectName: "projectLoadingLog"
                    padding: 10
                    readOnly: true
                    selectByMouse: true
                    textFormat: Text.PlainText
                    wrapMode: TextEdit.Wrap
                    font.pixelSize: 12
                    color: Theme.secondary
                    background: Item {}
                }
            }
        }
    }
}
