import "Theme.js" as Theme
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    spacing: 8
    property var controller: editor
    property string selectedMaterial: controller.structureMaterial
    property var catalog: []
    signal materialChosen(string state)
    function refresh() {
        catalog = controller.blockCatalog(search.text);
    }
    Component.onCompleted: refresh()
    Connections {
        target: root.controller
        function onCatalogChanged() {
            root.refresh();
        }
    }
    ReferencePicker {
        objectName:root.objectName+"Current";Layout.fillWidth:true
        controller:root.controller;selected:root.selectedMaterial
        onChosen:state=>{
            root.controller.selectBlock(state)
            root.materialChosen(root.controller.structureMaterial)
        }
        allowManual:false;allowStates:true
    }
    WorkbenchTextField {
        id: search
        objectName: "materialSearch"
        Layout.fillWidth: true
        placeholderText: "中文 / 拼音 / 首字母 / ID"
        selectByMouse: true
        onTextEdited: searchTimer.restart()
    }
    Timer {
        id: searchTimer
        interval: 180
        onTriggered: root.refresh()
    }
    Label {
        text: root.catalog.length + " 个匹配方块"
        color: Theme.muted
        font.pixelSize: 11
        Layout.leftMargin: 12
    }
    ListView {
        id: materials
        objectName: "materialResults"
        Layout.fillWidth: true
        Layout.preferredHeight: 240
        clip: true
        model: root.catalog
        ScrollBar.vertical: WorkbenchScrollBar {}
        boundsBehavior:Flickable.StopAtBounds
        delegate:ReferenceOption {
            material:true
            objectName:"materialChoice_"+code
            imageName:"materialPreview_"+code
            width:materials.width-13
            selected:root.selectedMaterial.split("[")[0]===code
            onClicked:{
                root.controller.selectBlock(code)
                root.materialChosen(root.controller.structureMaterial)
            }
        }
    }
    Label {
        text: root.selectedMaterial
        wrapMode: Text.WrapAnywhere
        Layout.fillWidth: true
        color: Theme.secondary
        font.pixelSize: 11
    }
    Repeater {
        model: root.selectedMaterial === controller.structureMaterial ? controller.materialProperties : []
        delegate: RowLayout {
            required property var modelData
            Layout.fillWidth: true
            Layout.rightMargin: 12
            Label {
                text: modelData.key
                Layout.fillWidth: true
                color: Theme.secondary
            }
            WorkbenchComboBox {
                model: modelData.values
                currentIndex: modelData.values.indexOf(modelData.value)
                Layout.preferredWidth: 145
                onActivated: {
                    controller.setBlockProperty(modelData.key, currentText);
                    root.materialChosen(controller.structureMaterial);
                }
            }
        }
    }
    Label {
        text: "模型状态按所选值放置；门的上下半、栅栏连接需分别指定，当前不模拟游戏邻居更新。"
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Theme.muted
        font.pixelSize: 11
    }
}
