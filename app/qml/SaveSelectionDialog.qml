import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Theme.js" as Theme

Dialog {
    id: panel
    objectName: "saveSelection"
    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    focus: true
    width: 540
    padding: 20
    closePolicy: busy || awaitingPath ? Popup.NoAutoClose : Popup.CloseOnEscape
    background: Rectangle { color: Theme.panel; radius: 6; border.color: Theme.border }

    property var rows: []
    property var queue: []
    property int completed: 0
    property bool busy: false
    property bool awaitingPath: false
    property url destination
    readonly property int selectedCount: rows.filter(r => r.picked).length
    signal pathRequested()

    function showChanges() {
        if (visible || editor.commandBusy || editor.exportBusy) return
        let items = editor.structureEditor.unsavedAssets().map(a =>
            ({ assetId: a.id, caption: a.name, kind: a.kind, picked: true }))
        if (editor.modified || !editor.projectPath || items.length)
            items.push({ assetId: "", caption: editor.projectName,
                kind: editor.modified || !editor.projectPath ? qsTr("场景") : qsTr("场景 · 同步资产"), picked: true })
        rows = items
        open()
    }
    function choose(index, checked) {
        rows = rows.map((r, i) => index < 0 || i === index ?
            ({assetId:r.assetId, caption:r.caption, kind:r.kind, picked:checked}) : r)
    }
    function prepare() {
        queue = rows.filter(r => r.picked)
        if (!editor.projectPath && queue.some(r => !r.assetId)) {
            awaitingPath = true
            pathRequested()
        } else startSaving("")
    }
    function startSaving(path) {
        awaitingPath = false
        destination = path
        completed = 0
        busy = true
        step.restart()
    }
    Timer {
        id: step
        interval: 32
        onTriggered: {
            if (panel.completed === panel.queue.length) {
                panel.busy = false
                panel.close()
                return
            }
            const row = panel.queue[panel.completed]
            const saved = row.assetId ? editor.structureEditor.saveDraft(row.assetId) :
                                        editor.save(panel.destination)
            if (!saved) {
                panel.busy = false
                panel.close()
                return
            }
            panel.completed++
            restart()
        }
    }
    contentItem: ColumnLayout {
        spacing: 14
        Label { text: panel.busy ? qsTr("正在保存") : qsTr("保存改动"); font.pixelSize: 19; color: Theme.text }
        RowLayout {
            visible: panel.rows.length > 0 && !panel.busy
            WorkbenchCheckBox {
                text: qsTr("全选")
                checked: panel.selectedCount === panel.rows.length
                onClicked: panel.choose(-1, checked)
            }
            Item { Layout.fillWidth: true }
            Label { text: qsTr("已选 ") + panel.selectedCount + " / " + panel.rows.length; color: Theme.secondary }
        }
        ListView {
            id: entries
            visible: panel.rows.length > 0 && !panel.busy
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(320, panel.rows.length * 40)
            clip: true
            model: panel.rows
            ScrollBar.vertical: WorkbenchScrollBar {}
            delegate: Rectangle {
                required property var modelData
                required property int index
                width: entries.width - 14
                height: 40
                color: pick.hovered ? Theme.hover : Theme.field
                RowLayout {
                    anchors.fill: parent
                    anchors.rightMargin: 12
                    WorkbenchCheckBox {
                        id: pick
                        objectName: "saveRow-" + (modelData.assetId || "scene")
                        Layout.fillWidth: true
                        text: modelData.caption
                        checked: modelData.picked
                        onClicked: panel.choose(index, checked)
                    }
                    Label { color: Theme.secondary; text: modelData.kind }
                }
            }
        }
        Label {
            visible: !panel.busy
            text: !panel.rows.length ? qsTr("没有需要保存的改动") : panel.rows.length > 1 ?
                qsTr("先保存勾选的资产，再保存场景。未勾选的改动会保留在编辑器中。") : qsTr("场景包含地形、道路和实例等改动。")
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.secondary
        }
        RowLayout {
            visible: panel.busy
            Label {
                Layout.fillWidth: true
                elide: Text.ElideMiddle
                text: panel.queue[panel.completed]?.caption ?? qsTr("已完成")
                color: Theme.text
            }
            Label { text: panel.completed + " / " + panel.queue.length; color: Theme.secondary }
        }
        BlueProgressBar { visible: panel.busy; Layout.fillWidth: true; to: Math.max(1, panel.queue.length); value: panel.completed }
        RowLayout {
            visible: !panel.busy
            enabled: !panel.awaitingPath
            Item { Layout.fillWidth: true }
            WorkbenchButton { text: panel.rows.length ? qsTr("取消") : qsTr("关闭"); onClicked: panel.close() }
            WorkbenchButton {
                objectName: "confirmSaveSelection"
                text: qsTr("保存所选")
                visible: panel.rows.length > 0
                enabled: panel.selectedCount > 0 && !editor.commandBusy && !editor.exportBusy
                onClicked: panel.prepare()
            }
        }
    }
}
