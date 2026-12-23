import "Theme.js" as Theme
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
Dialog {
 id:dialog;objectName:"newWorldDialog"
 property bool projectCopy:false
 title:projectCopy?qsTr("另存为目录项目"):qsTr("新建项目");modal:true;width:580
 signal projectCreated()
 function urlForPath(path){return "file:///"+encodeURI(path.replace(/\\/g,"/")).replace(/#/g,"%23").replace(/\?/g,"%3F")}
 FolderDialog {id:parentPicker;title:qsTr("选择项目父目录");onAccepted:projectParent.text=decodeURIComponent(String(selectedFolder).replace(/^file:\/\/\//,""))}
 onOpened:{if(!projectCopy)terrainType.currentIndex=1;projectParent.text=editor.defaultProjectsPath;projectName.forceActiveFocus()}
 footer:DialogButtonBox {
  WorkbenchButton{text:qsTr("取消");DialogButtonBox.buttonRole:DialogButtonBox.RejectRole;onClicked:dialog.reject()}
  WorkbenchButton{objectName:"createDirectoryProject";text:dialog.projectCopy?qsTr("保存项目副本"):qsTr("创建项目");DialogButtonBox.buttonRole:DialogButtonBox.ActionRole
   onClicked:{const ok=dialog.projectCopy?editor.copyProject(dialog.urlForPath(projectParent.text),projectName.text.trim()):editor.createProject(dialog.urlForPath(projectParent.text),projectName.text.trim(),mapWidth.value,mapDepth.value,seed.value,baseHeight.value-64,variation.value,seaLevel.value,terrainType.currentIndex===1);if(ok){dialog.close();dialog.projectCreated()}}}
 }

 contentItem:ColumnLayout {
  spacing:12
  Label{text:qsTr("项目名称");color:Theme.secondary}
  WorkbenchTextField{id:projectName;objectName:"newProjectName";Layout.fillWidth:true;placeholderText:qsTr("我的世界项目");maximumLength:128;text:qsTr("新项目")}
  Label{text:qsTr("保存位置");color:Theme.secondary}
  RowLayout {Layout.fillWidth:true;WorkbenchTextField{id:projectParent;objectName:"newProjectParent";Layout.fillWidth:true;text:editor.defaultProjectsPath} WorkbenchButton{text:qsTr("浏览…");onClicked:parentPicker.open()}}
  Label{text:projectParent.text+"/"+projectName.text;elide:Text.ElideMiddle;Layout.fillWidth:true;color:Theme.muted}
  Label{visible:!dialog.projectCopy;text:"Minecraft Java 1.20.1 · Y −64…319";color:Theme.secondary}
  GridLayout {
   visible:!dialog.projectCopy;columns:2;columnSpacing:16;rowSpacing:10;Layout.fillWidth:true
   Label{text:qsTr("尺寸预设")}
   WorkbenchComboBox{id:mapSize;model:["128 × 128","256 × 256",qsTr("512 × 512 · 实验"),qsTr("1024 × 1024 · 实验"),qsTr("2048 × 2048 · 实验"),qsTr("3072 × 3072 · 实验"),qsTr("4096 × 4096 · 实验"),qsTr("8192 × 8192 · 实验"),qsTr("16384 × 16384 · 实验")];Layout.fillWidth:true;onActivated:{const sizes=[128,256,512,1024,2048,3072,4096,8192,16384];mapWidth.value=sizes[currentIndex];mapDepth.value=sizes[currentIndex]}}
   Label{text:qsTr("宽度 X（格）")}
   WorkbenchSpinBox{id:mapWidth;objectName:"newMapWidth";from:32;to:16384;value:128;editable:true;Layout.fillWidth:true}
   Label{text:qsTr("长度 Z（格）")}
   WorkbenchSpinBox{id:mapDepth;objectName:"newMapDepth";from:32;to:16384;value:128;editable:true;Layout.fillWidth:true}
   Label{text:qsTr("地形类型")}
   WorkbenchComboBox{id:terrainType;objectName:"newTerrainType";currentIndex:1;model:[qsTr("丘陵"),qsTr("平坦")];Layout.fillWidth:true}
   Label{text:qsTr("种子")}
   WorkbenchSpinBox{id:seed;from:-1000000;to:1000000;value:2026;editable:true;Layout.fillWidth:true}
   Label{text:qsTr("地壳厚度")}
   WorkbenchSpinBox{id:baseHeight;objectName:"crustThickness";from:1;to:382;value:88;editable:true;Layout.fillWidth:true;ToolTip.visible:hovered;ToolTip.text:qsTr("从基岩上方算起，地表 Y = ")+(value-64)}
   Label{visible:terrainType.currentIndex===0;text:qsTr("起伏幅度")}
   WorkbenchSpinBox{id:variation;visible:terrainType.currentIndex===0;from:0;to:128;value:12;editable:true;Layout.fillWidth:true}
   Label{text:qsTr("海面高度")}
   WorkbenchSpinBox{id:seaLevel;from:-64;to:319;value:12;editable:true;Layout.fillWidth:true}
  }
  Label{text:qsTr("自动使用默认 Minecraft 资源。相同种子和参数生成相同地形。长宽可独立填写 32–16384 格。大图默认显示全貌，远景采用简化体素轮廓。双击远处地表或通过“视图 → 跳转至坐标”进入附近的精确编辑；点击地图图标返回全图。");wrapMode:Text.WordWrap;Layout.fillWidth:true;color:Theme.secondary}
 }

}
