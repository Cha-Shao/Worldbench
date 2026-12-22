import "Theme.js" as Theme
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
Dialog {
 id:dialog;objectName:"surfaceThemeDialog"
 title:qsTr("地表高度主题");modal:true;width:880;height:570
 x:(parent.width-width)/2;y:Math.max(5,(parent.height-height)/2)
 ListModel{id:bands}
 function reload(){
  const t=editor.surfaceTheme
  enabledBox.checked=t.enabled;beaches.checked=t.beaches
  edgeNoise.value=t.noise;edgeScale.value=t.scale;seed.value=t.seed
  bands.clear()
  for(var i=0;i<t.bands.length;i++)bands.append(t.bands[i])
 }
 function apply(){
  var rows=[]
  for(var i=0;i<bands.count;i++){const b=bands.get(i);rows.push({minHeight:b.minHeight,name:b.name,surface:b.surface,subsurface:b.subsurface,depth:b.depth})}
  if(editor.applySurfaceTheme({enabled:enabledBox.checked,beaches:beaches.checked,noise:edgeNoise.value,scale:edgeScale.value,seed:seed.value,bands:rows}))reload()
 }
 function chooseMaterial(index,role){
  const row=ranges.itemAtIndex(index)
  if(row)row.choose(role)
 }
 onOpened:reload()
 contentItem:ColumnLayout {
  spacing:12
  RowLayout{
   WorkbenchCheckBox {id:enabledBox;objectName:"themeEnabled";text:qsTr("启用高度主题")}
   WorkbenchCheckBox {id:beaches;text:qsTr("水位附近及以下使用沙滩材料");enabled:enabledBox.checked}
   Item{Layout.fillWidth:true}
   HelpIcon {hint:qsTr("勾选后点击“应用并预览”才会生效，修改参数后需要重新应用。关闭时区间和边界噪声不会改变地表。独立涂绘和挖空优先保留。")}
  }
  Label{objectName:"themeStateHint";text:!enabledBox.checked?qsTr("主题未启用"):!editor.surfaceTheme.enabled?qsTr("尚未应用"):qsTr("主题已启用");color:!enabledBox.checked||!editor.surfaceTheme.enabled?Theme.warning:Theme.secondary}
  RowLayout{
   spacing:8
   Label{text:qsTr("区间名称");Layout.preferredWidth:132}
   Label{text:qsTr("起始 Y");Layout.preferredWidth:115}
   Label{text:qsTr("表层方块");Layout.preferredWidth:170}
   Label{text:qsTr("下层方块");Layout.preferredWidth:170}
   Label{text:qsTr("总厚度（格）");Layout.preferredWidth:112}
  }
  ListView {
   id:ranges;objectName:"themeRanges";Layout.fillWidth:true;Layout.fillHeight:true;clip:true;spacing:7;model:bands;enabled:enabledBox.checked
   ScrollBar.vertical: WorkbenchScrollBar {}
   delegate:RowLayout {
    required property int index
    required property string name
    required property int minHeight
    required property int surface
    required property int subsurface
    required property int depth
    id:row;width:ranges.width-14;spacing:8
    WorkbenchTextField {text:row.name;Layout.preferredWidth:132;selectByMouse:true;maximumLength:64;onTextEdited:bands.setProperty(row.index,"name",text)}
    Item {
     Layout.preferredWidth:115;Layout.preferredHeight:40
     Label{objectName:"themeDefaultBand";anchors.centerIn:parent;visible:row.index===0;text:qsTr("默认区间");color:Theme.secondary}
     WorkbenchSpinBox{objectName:"themeHeight"+row.index;anchors.fill:parent;visible:row.index>0;from:-63;to:318;value:row.minHeight;onValueModified:bands.setProperty(row.index,"minHeight",value)}
    }
    function choose(role){if(role==="surface")topBlock.open();else subBlock.open()}
    function change(role,value){
     const id=editor.resolveThemeMaterial(value)
     if(id>=0)bands.setProperty(row.index,role,id)
    }
    ReferencePicker {
     id:topBlock;objectName:"bandSurface_"+row.index;choicePrefix:"themeMaterialRow_"
     Layout.preferredWidth:170;compact:true;allowManual:false;fullBlocksOnly:true
     selected:editor.themeBlockName(row.surface);label:editor.themeMaterialLabel(row.surface)
     onChosen:v=>row.change("surface",v)
    }
    ReferencePicker {
     id:subBlock;objectName:"bandUnder_"+row.index;choicePrefix:"themeMaterialRow_"
     Layout.preferredWidth:170;compact:true;allowManual:false;fullBlocksOnly:true
     selected:editor.themeBlockName(row.subsurface);label:editor.themeMaterialLabel(row.subsurface)
     onChosen:v=>row.change("subsurface",v)
    }
    WorkbenchSpinBox{from:1;to:32;value:row.depth;Layout.preferredWidth:112;onValueModified:bands.setProperty(row.index,"depth",value)}
    WorkbenchButton {text:"×";Layout.preferredWidth:34;enabled:row.index>0;onClicked:bands.remove(row.index);ToolTip.visible:hovered;ToolTip.text:qsTr("删除此高度区间")}
   }
  }
  RowLayout {
   WorkbenchButton {objectName:"addThemeBand";text:qsTr("+ 高度区间");enabled:enabledBox.checked&&bands.count<16&&bands.count>0&&bands.get(bands.count-1).minHeight<318;onClicked:{const y=bands.get(bands.count-1).minHeight;bands.append({minHeight:Math.min(318,y+16),name:qsTr("新区间"),surface:3,subsurface:3,depth:4})}}
   HelpIcon {hint:qsTr("默认区间从 −63 覆盖至下一起点，无需设置起点。其他行可编辑，厚度含表层。")}
  }
  RowLayout {
   enabled:enabledBox.checked
   Label{text:qsTr("边界噪声幅度")}
   WorkbenchSpinBox{id:edgeNoise;objectName:"themeNoise";from:0;to:32;Layout.preferredWidth:112}
   Label{text:qsTr("格　尺度")}
   WorkbenchSpinBox{id:edgeScale;from:1;to:256;Layout.preferredWidth:112}
   Label{text:qsTr("种子")}
   WorkbenchSpinBox{id:seed;from:-1000000;to:1000000;Layout.preferredWidth:150}
   HelpIcon {hint:qsTr("噪声只改变区间分界附近的材料，不改变山高。分界 Y=30、幅度 8 格时主要影响 Y=22–38。单一区间、相同材料或沙滩覆盖区域可能看不出变化。")}
   Item{Layout.fillWidth:true}
  }
  RowLayout {
   Item{Layout.fillWidth:true}
   WorkbenchButton {objectName:"applySurfaceTheme";text:qsTr("应用并预览");enabled:!editor.commandBusy&&!editor.exportBusy;onClicked:dialog.apply()}
   WorkbenchButton {text:qsTr("关闭");onClicked:dialog.close()}
  }
 }
}
