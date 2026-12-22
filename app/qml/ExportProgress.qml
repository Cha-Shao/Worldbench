import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Theme.js" as Theme

Window {
    id: progress
    objectName: "exportProgressWindow"
    flags: Qt.Dialog | Qt.WindowTitleHint | Qt.WindowCloseButtonHint
    title: qsTr("Worldbench · 导出 Minecraft")
    width: 580; height: 390
    minimumWidth: 430; minimumHeight: 300
    color: Theme.window
    property string heading
    property int lastPercent: 0
    property bool cancelling: false

    function appendLine(line) {
        log.append(Qt.formatTime(new Date(), "hh:mm:ss") + "    " + line)
    }
    function present() {
        showNormal()
        raise()
    }
    Connections {
        target: editor
        function onExportStarted(path, selection) {
            progress.cancelling = false
            progress.lastPercent = 0
            progress.heading = selection ? qsTr("正在导出选区") : qsTr("正在导出整个场景")
            log.clear()
            progress.appendLine(qsTr("已创建场景快照 · Minecraft Java 1.20.1"))
            progress.appendLine(qsTr("目标目录  ") + path)
            progress.present()
        }
        function onExportAdvanced(chunks, total) {
            const percent = Math.floor(100 * chunks / total)
            if (percent >= progress.lastPercent + 10 || chunks === total) {
                progress.appendLine(qsTr("已处理 ") + chunks + " / " + total + qsTr(" 个区块"))
                progress.lastPercent = percent
            }
            if (chunks === total) progress.appendLine(qsTr("正在完成存档写入…"))
        }
        function onExportFinished(success, message) {
            progress.heading = success ? qsTr("导出完成") : progress.cancelling ? qsTr("导出已停止") : qsTr("导出失败")
            progress.appendLine(message)
        }
    }
    ColumnLayout {
        anchors.fill: parent; anchors.margins: 20; spacing: 14
        RowLayout {
            Label { text: progress.heading; color: Theme.text; font.pixelSize: 18; Layout.fillWidth: true }
            Label { text: editor.exportProgress + "%"; color: Theme.accent; font.pixelSize: 16 }
        }
        BlueProgressBar { Layout.fillWidth: true; to: 100; value: editor.exportProgress }
        Rectangle {
            Layout.fillWidth: true; Layout.fillHeight: true; radius: 4; color: Theme.field
            WorkbenchScrollView {
                anchors.fill: parent; anchors.margins: 8
                clip: true
                TextArea {
                    id: log
                    objectName: "exportLog"
                    readOnly: true
                    selectByMouse: true
                    textFormat: Text.PlainText
                    wrapMode: TextEdit.Wrap
                    rightPadding: 18
                    color: Theme.secondary
                    background: Item {}
                    font.pixelSize: 13
                    onTextChanged: cursorPosition = length
                }
            }
        }
        RowLayout {
            Item { Layout.fillWidth: true }
            WorkbenchButton {
                visible: editor.exportBusy
                text: progress.cancelling ? qsTr("正在取消…") : qsTr("取消导出")
                enabled: !progress.cancelling
                onClicked: {
                    progress.cancelling = true
                    progress.appendLine(qsTr("正在取消导出…"))
                    editor.cancelExport()
                }
            }
            WorkbenchButton { text: editor.exportBusy ? qsTr("后台运行") : qsTr("关闭"); onClicked: progress.hide() }
        }
    }
}
