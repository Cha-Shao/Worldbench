import "Theme.js" as Theme
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

ColumnLayout {
 id:root;objectName:"creationDetailsPanel"
 property var detailsData:editor.creationDetails
 property string objectKind:detailsData.kind||""
 property string objectId:detailsData.id||""
 property bool parameterGesture:false
 property var gestureStart:{}
 property int valueEpoch:0
 property var parameterSpecs:[]
 property string parameterSignature:""
 function refreshParameters(){let g=editor.graphData(detailsData.graphId||""),specs=(g.nodes||[]).filter(n=>n.type==="parameter"),sig=JSON.stringify(specs);if(sig!==parameterSignature){parameterSignature=sig;parameterSpecs=specs}}
 function beginParameter(){gestureStart=detailsData;parameterGesture=editor.beginCreationParameterEdit()}
 function finishParameter(cancel){if(parameterGesture){parameterGesture=false;editor.endCreationParameterEdit(cancel);valueEpoch++}}
 onObjectIdChanged:finishParameter(true)
 onVisibleChanged:if(!visible)finishParameter(true)
 onDetailsDataChanged:refreshParameters()
 Component.onDestruction:finishParameter(true)
 spacing:9
 function patch(key,value,preview){
  if(JSON.stringify(detailsData[key])===JSON.stringify(value))return
  let changes={};changes[key]=value;let data={kind:objectKind,id:objectId,changes:changes}
  if(preview){if(parameterGesture)editor.previewCreationParameter("patch",data)}
  else editor.creationEdit("patch",data)
 }
 PanelHeading {
  Layout.leftMargin:12;Layout.rightMargin:8
  title:root.objectKind==="waterSystems"?qsTr("水系 · ")+root.detailsData.count+qsTr(" 个节点"):root.objectKind==="volumes"?(root.detailsData.surfaceMaterial?qsTr("地表材质范围"):qsTr("PCG 范围")):root.objectKind==="presets"?qsTr("结构实例"):root.objectKind==="waterNodes"?(root.detailsData.excludeSea?qsTr("排除海水"):root.detailsData.basin?qsTr("湖泊"):qsTr("河道节点")):qsTr("道路对象")
  glyph:root.objectKind==="waterSystems"?"water":root.objectKind==="waterNodes"?(root.detailsData.excludeSea?"excludeSea":root.detailsData.basin?"lake":"river"):root.objectKind==="presets"?"open":root.objectKind==="volumes"?(root.detailsData.surfaceMaterial?"material":"graph"):"road"
  hint:root.objectKind==="volumes"?qsTr("资产保留节点图、依赖、尺寸、过渡和参数。跨工程时解除地貌绑定，从资产库拖入后可重新绑定。"):
       root.objectKind==="roadNodes"?qsTr("拖动视口中节点旁的 ＋ 到另一节点，或在下方选择终点。"):""
 }
 WorkbenchTextField {visible:root.objectKind!=="waterSystems";Layout.fillWidth:true;Layout.leftMargin:12;Layout.rightMargin:12;text:root.detailsData.name||"";onEditingFinished:root.patch("name",text)}
 Loader {
  Layout.fillWidth:true;Layout.leftMargin:12;Layout.rightMargin:12
  active:["waterNodes","waterSystems"].includes(root.objectKind);visible:active
  sourceComponent:Component{WaterDetails {source:root.detailsData}}
 }
 ColumnLayout {
  visible:root.objectKind==="roadNodes"
  Layout.fillWidth:true;Layout.leftMargin:12;Layout.rightMargin:12
  id:roadDetails
  property var other:[]
  property var attached:[]
  function refresh(){
   if(!visible||!root.objectId)return
   const nodes=editor.roadNodesSnapshot()
   const names=new Map()
   for(const n of nodes)names.set(n.id,n.name)
   const used=new Set([root.objectId])
   const links=[]
   for(const e of editor.roadEdgesSnapshot()){
    if(e.from!==root.objectId&&e.to!==root.objectId)continue
    const end=e.from===root.objectId?e.to:e.from
    used.add(end)
    links.push({id:e.id,width:e.width,name:names.get(end)||""})
   }
   other=nodes.filter(n=>n.enabled&&!used.has(n.id))
   attached=links
  }
  Connections {target:editor;function onChanged(){if(roadDetails.visible)Qt.callLater(roadDetails.refresh)}}
  onVisibleChanged:if(visible)Qt.callLater(refresh)
  Component.onCompleted:refresh()
  Label {text:qsTr("新建连接使用的路网资产");color:Theme.secondary}
  ReferencePicker {
   objectName:"roadNodeStyle";Layout.fillWidth:true;kind:"road"
   selected:root.detailsData.styleId||"";label:selected?"":qsTr("使用默认路面")
   allowClear:true;onChosen:id=>root.patch("styleId",id)
  }
  RowLayout {
   Layout.fillWidth:true
   Label {text:qsTr("地面抬升（格）");color:Theme.secondary;Layout.fillWidth:true}
   WorkbenchSpinBox {
    objectName:"roadNodeLift";from:0;to:64;value:root.detailsData.lift??0;Layout.preferredWidth:108
    onValueModified:if(!scrubbing)root.patch("lift",value)
    onScrubFinished:cancelled=>{if(!cancelled)root.patch("lift",value)}
   }
  }
  RowLayout {
   Layout.fillWidth:true
   Label {text:qsTr("弯曲程度（%）");color:Theme.secondary;Layout.fillWidth:true}
   WorkbenchSpinBox {
    objectName:"roadNodeCurve";from:0;to:100;value:root.detailsData.curve??0;Layout.preferredWidth:108
    onValueModified:if(!scrubbing)root.patch("curve",value)
    onScrubFinished:cancelled=>{if(!cancelled)root.patch("curve",value)}
   }
  }
  WorkbenchCheckBox {
   objectName:"roadNodeRoute";text:qsTr("按地形自动寻路")
   checked:root.detailsData.autoRoute??false
   onToggled:root.patch("autoRoute",checked)
   ToolTip.visible:hovered;ToolTip.text:qsTr("跟随节点的路段只要一端开启寻路就会尝试绕过陡坡。两端都关闭可沿原地表铺设。")
  }
  Label {text:qsTr("连接道路");font.bold:true}
  RowLayout {
   Layout.fillWidth:true;visible:roadTarget.count>0
   SceneNodePicker {id:roadTarget;objectName:"roadTarget";Layout.fillWidth:true;Layout.minimumWidth:0;nodes:parent.parent.other}
   WorkbenchButton {
    implicitWidth:32;enabled:!!roadTarget.currentValue;onClicked:editor.connectRoadNodes(root.objectId,roadTarget.currentValue,5)
    ToolTip.visible:hovered;ToolTip.text:qsTr("连接到所选终点");Accessible.name:ToolTip.text
    contentItem:Item{WorkbenchGlyph{anchors.centerIn:parent;kind:"link"}}
   }
  }
  ListView {
   model:roadDetails.attached
   Layout.fillWidth:true;Layout.preferredHeight:Math.min(6,count)*34
   clip:true;reuseItems:true
   ScrollBar.vertical:WorkbenchScrollBar {}
   delegate:RowLayout {
    required property var modelData
    width:ListView.view.width-10;height:34
    Label {
     Layout.fillWidth:true;elide:Text.ElideRight
     text:modelData.name+" · "+modelData.width+qsTr(" 格")
    }
    WorkbenchButton {
     implicitWidth:28;flat:true;ToolTip.visible:hovered;ToolTip.text:qsTr("断开道路");Accessible.name:ToolTip.text
     contentItem:Item{WorkbenchGlyph{anchors.centerIn:parent;kind:"trash"}}
     onClicked:editor.creationEdit("remove",{kind:"roadEdges",id:modelData.id})
    }
   }
  }
 }
 ColumnLayout {
  id:reference
  objectName:"creationAssetReference"
  readonly property bool range:root.objectKind==="volumes"
  visible:range||root.objectKind==="presets"
  Layout.fillWidth:true;Layout.leftMargin:12;Layout.rightMargin:12;spacing:5
  Label {text:reference.range?(root.detailsData.surfaceMaterial?qsTr("地表材质"):qsTr("散布图")):qsTr("结构资产");color:Theme.secondary}
  ReferencePicker {
   objectName:"instanceAsset"
   Layout.fillWidth:true;Layout.minimumWidth:0
   version:root.detailsData.referenceKey||""
   label:root.detailsData.referenceName||""
   kind:reference.range?"graph":"structure"
   filterKind:reference.range?(root.detailsData.surfaceMaterial?"material":"graph"):""
   selected:reference.range?(root.detailsData.graphId||""):(root.detailsData.assetId||"")
   onChosen:id=>root.patch(reference.range?"graphId":"assetId",id)
  }
 }
 Repeater {
  model:root.objectKind==="volumes"?[{key:"min",name:qsTr("范围下界")},{key:"max",name:qsTr("范围上界")},{key:"rotation",name:qsTr("旋转（度）")}]:root.objectKind==="presets"?[{key:"position",name:qsTr("位移")},{key:"rotation",name:qsTr("旋转（Y 轴90°步进）")},{key:"scale",name:qsTr("整数缩放 / 负值镜像")}]:root.objectKind==="roadNodes"?[{key:"position",name:qsTr("节点位置")}]:[]
  delegate:ColumnLayout {
   required property var modelData
   id:triplet;Layout.fillWidth:true;Layout.leftMargin:12;Layout.rightMargin:12
   Label{text:triplet.modelData.name;color:Theme.secondary}
   RowLayout {
    Layout.fillWidth:true
    Repeater {model:3
     delegate:ColumnLayout {required property int index;Layout.fillWidth:true;Layout.minimumWidth:0;Layout.preferredWidth:1
      Label{text:["X","Y","Z"][index];color:["#e88b8b","#9bd497","#70a9ff"][index]}
      WorkbenchSpinBox {objectName:"creation_"+triplet.modelData.key+"_"+index;Layout.fillWidth:true;Layout.minimumWidth:0;Layout.preferredWidth:1;compact:true;
       property bool scaleField:root.objectKind==="presets"&&triplet.modelData.key==="scale"
       enabled:!(root.objectKind==="presets"&&triplet.modelData.key==="rotation"&&index!==1)
       from:scaleField?-8:root.objectKind==="volumes"&&triplet.modelData.key==="max"?Math.floor(root.detailsData.min[index])+1:-100000
       to:scaleField?8:root.objectKind==="volumes"&&triplet.modelData.key==="min"?Math.ceil(root.detailsData.max[index])-1:100000
       value:{root.valueEpoch;return (root.detailsData[triplet.modelData.key]||[0,0,0])[index]}
       stepSize:triplet.modelData.key==="rotation" && root.objectKind==="presets"?90:1;dragStep:stepSize
       onScrubStarted:root.beginParameter();onScrubFinished:function(cancelled){root.finishParameter(cancelled)}
       onValueModified:{let v=(root.detailsData[triplet.modelData.key]||[0,0,0]).slice();v[index]=scaleField&&scrubbing&&value===0?((root.gestureStart.scale||[1,1,1])[index]>0?-1:1):value;root.patch(triplet.modelData.key,v,scrubbing)}
      }
     }
    }
   }
  }
 }
 ColumnLayout {
  visible:root.objectKind==="volumes";Layout.fillWidth:true;Layout.margins:12
  Label{text:qsTr("过渡宽度（格）")}
  WorkbenchSpinBox {objectName:"creation_transition";from:0;to:4096;value:{root.valueEpoch;return root.detailsData.transition||0}
   onScrubStarted:root.beginParameter();onScrubFinished:function(cancelled){root.finishParameter(cancelled)};onValueModified:root.patch("transition",value,scrubbing)}
  Label{text:qsTr("实例参数覆盖");font.bold:true}
  Repeater {model:root.parameterSpecs
   delegate:RowLayout {required property var modelData;Layout.fillWidth:true;Label{text:modelData.parameters.name||qsTr("参数");Layout.fillWidth:true}
    WorkbenchSpinBox{objectName:"creation_override_"+modelData.parameters.name;onScrubStarted:root.beginParameter();onScrubFinished:function(cancelled){root.finishParameter(cancelled)};from:-100000000;to:100000000;value:Math.round(((root.detailsData.overrides||{})[modelData.parameters.name]===undefined?modelData.parameters.default:(root.detailsData.overrides||{})[modelData.parameters.name])*1000);textFromValue:function(v){return String(v/1000)};valueFromText:function(t){return Math.round(Number(t)*1000)};stepSize:100;onValueModified:{let p=Object.assign({},root.detailsData.overrides||{});p[modelData.parameters.name]=value/1000;root.patch("overrides",p,scrubbing)}}
   }
  }
  Label{text:qsTr("随机种子")}
  WorkbenchSpinBox {objectName:"creation_seed";from:0;to:1000000;value:{root.valueEpoch;return root.detailsData.seed===undefined?1:root.detailsData.seed}
   onScrubStarted:root.beginParameter();onScrubFinished:function(cancelled){root.finishParameter(cancelled)};onValueModified:root.patch("seed",value,scrubbing)}
  Label{text:qsTr("绑定地貌实例（空为独立范围）");color:Theme.secondary}
  RowLayout {
   Layout.fillWidth:true;spacing:9
   ReferencePicker {
    Layout.fillWidth:true;Layout.minimumWidth:0
    version:root.detailsData.terrainKey||""
    kind:"terrain";options:visible&&root.detailsData.valid?editor.sceneNodesSnapshot().filter(n=>n.kind==="heightmap"):[]
    selected:root.detailsData.sourceId||""
    label:selected?"":qsTr("独立范围");allowClear:true
    onChosen:id=>root.patch("sourceId",id)
   }
  }
  WorkbenchCheckBox {text:qsTr("仅实际贡献区域");checked:root.detailsData.contributionOnly!==false;onToggled:root.patch("contributionOnly",checked)}
 }
 WorkbenchButton {objectName:"storePcgAsset";Layout.margins:12;text:qsTr("将范围加入资产库");visible:root.objectKind==="volumes";onClicked:editor.storePcgAsset(root.detailsData.id)}
 WorkbenchButton {Layout.margins:12;text:qsTr("保存为资产预设…");visible:root.objectKind==="presets";onClicked:{presetFile.currentFolder=editor.dialogFolder("assetPresetSave");presetFile.open()}}
 FileDialog{id:presetFile;fileMode:FileDialog.SaveFile;nameFilters:[qsTr("Worldbench资产 (*.wbasset)")];onRejected:editor.rememberDialogFolder("assetPresetSave",currentFolder,true);onAccepted:{editor.rememberDialogFolder("assetPresetSave",selectedFile);editor.saveAssetPreset(root.detailsData.id,selectedFile)}}
 WorkbenchButton {Layout.margins:12;text:qsTr("删除此对象");visible:root.objectKind!=="waterSystems";onClicked:editor.creationEdit("remove",{kind:root.detailsData.kind,id:root.detailsData.id})}
}
