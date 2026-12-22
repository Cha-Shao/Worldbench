import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import "Theme.js" as Theme

Dialog {
    id:dialog
    objectName:"minecraftImportDialog"
    title:qsTr("导入 Minecraft Java 存档")
    property bool requested:false
    modal:true
    width:580
    function urlFor(path) {
        return "file:///"+encodeURI(path.replace(/\\/g,"/")).replace(/#/g,"%23").replace(/\?/g,"%3F")
    }
    function local(url) { return decodeURIComponent(String(url).replace(/^file:\/\/\//,"")) }
    onOpened: {
        if (!destination.text) destination.text=editor.defaultProjectsPath
        source.forceActiveFocus()
    }
    FolderDialog {
        id:sourcePicker; title:qsTr("选择含 level.dat 和 region 的存档目录")
        onAccepted:{
            source.text=dialog.local(selectedFolder)
            project.text=source.text.split("/").pop()
        }
    }
    FolderDialog {
        id:destinationPicker;title:qsTr("选择新项目的保存位置")
        onAccepted:destination.text=dialog.local(selectedFolder)
    }
    contentItem:ColumnLayout {
        spacing:10
        Label {text:qsTr("主世界存档");color:Theme.secondary}
        RowLayout {
            WorkbenchTextField {id:source;objectName:"minecraftSource";Layout.fillWidth:true;placeholderText:qsTr("请先解压地图，选择包含 level.dat 的文件夹")}
            WorkbenchButton {text:qsTr("浏览…");onClicked:sourcePicker.open()}
        }
        Label {text:qsTr("项目名称");color:Theme.secondary}
        WorkbenchTextField {id:project;objectName:"minecraftName";maximumLength:128;Layout.fillWidth:true;placeholderText:qsTr("新建独立项目")}
        Label {text:qsTr("保存位置");color:Theme.secondary}
        RowLayout {
            WorkbenchTextField {id:destination;objectName:"minecraftDestination";Layout.fillWidth:true}
            WorkbenchButton {text:qsTr("浏览…");onClicked:destinationPicker.open()}
        }
        Label {text:destination.text+"/"+project.text;elide:Text.ElideMiddle;Layout.fillWidth:true;color:Theme.muted}
        CheckBox {id:substitute; text:qsTr("未知方块转石头（默认遇到不支持的方块时停止）")}
        CheckBox {id:crop;objectName:"minecraftCrop";text:qsTr("仅导入指定范围（1 区块 = 16 × 16 格）")}
        GridLayout {
            visible:crop.checked;columns:4;Layout.fillWidth:true
            Label {text:qsTr("起点 X")}
            WorkbenchSpinBox {id:fromX;from:-1875000;to:1875000;editable:true;Layout.fillWidth:true}
            Label {text:qsTr("起点 Z")}
            WorkbenchSpinBox {id:fromZ;from:-1875000;to:1875000;editable:true;Layout.fillWidth:true}
            Label {text:qsTr("宽度")}
            WorkbenchSpinBox {id:spanX;from:1;to:1024;value:64;editable:true;Layout.fillWidth:true}
            Label {text:qsTr("长度")}
            WorkbenchSpinBox {id:spanZ;from:1;to:1024;value:64;editable:true;Layout.fillWidth:true}
        }
        Label {
            Layout.fillWidth:true;wrapMode:Text.WordWrap;color:Theme.secondary
            text:qsTr("自动识别 Anvil 方块格式，转换到 Java 1.20.1 · Y −64…319。单次最多 4096² 格。请先关闭正在运行的地图。")
        }
        Label {
            Layout.fillWidth:true;wrapMode:Text.WordWrap;color:Theme.muted
            text:qsTr("原存档保持不变。仅导入方块与地表群系，不含玩家、实体、容器内容和命令数据。")
        }
    }
    footer:DialogButtonBox {
        WorkbenchButton {text:qsTr("取消");DialogButtonBox.buttonRole:DialogButtonBox.RejectRole;onClicked:dialog.reject()}
        WorkbenchButton {
            objectName:"startMinecraftImport";text:qsTr("导入到新项目")
            DialogButtonBox.buttonRole:DialogButtonBox.ActionRole
            enabled:source.text.trim() && project.text.trim() && destination.text.trim() && !editor.commandBusy
            onClicked:{
                const area={substituteUnknown:substitute.checked,crop:crop.checked,x:fromX.value,z:fromZ.value,width:spanX.value,depth:spanZ.value}
                if(editor.importMinecraft(dialog.urlFor(source.text.trim()),dialog.urlFor(destination.text.trim()),project.text.trim(),area)) {
                    dialog.requested=true
                    dialog.close()
                }
            }
        }
    }
}
