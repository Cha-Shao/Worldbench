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
 Label {text:root.objectKind==="volumes"?(root.detailsData.surfaceMaterial?"地表材质范围":"PCG 范围"):root.objectKind==="presets"?"结构实例":"道路对象";font.bold:true;Layout.margins:12}
 WorkbenchTextField {Layout.fillWidth:true;Layout.leftMargin:12;Layout.rightMargin:12;text:root.detailsData.name||"";onEditingFinished:root.patch("name",text)}
 ColumnLayout {
  visible:root.objectKind==="roadNodes"
  Layout.fillWidth:true;Layout.leftMargin:12;Layout.rightMargin:12
  property var other:visible?editor.roadNodes.filter(n=>n.id!==root.objectId && n.enabled &&
    !editor.roadEdges.some(e=>(e.from===root.objectId && e.to===n.id)||(e.to===root.objectId && e.from===n.id))):[]
  Label {text:"连接道路";font.bold:true}
  Label {
   Layout.fillWidth:true;wrapMode:Text.Wrap;color:Theme.secondary
   text:"拖动视口中节点旁的 ＋ 到另一节点，或在下方选择终点。"
  }
  WorkbenchComboBox {id:roadTarget;Layout.fillWidth:true;textRole:"name";valueRole:"id";model:parent.other
   displayText:count?currentText:"请再放置一个道路节点"
  }
  WorkbenchButton {text:"连接到所选终点";visible:roadTarget.count>0;enabled:!!roadTarget.currentValue;onClicked:editor.connectRoadNodes(root.objectId,roadTarget.currentValue,5)}
  Repeater {
   model:root.objectKind==="roadNodes"?editor.roadEdges.filter(e=>e.from===root.objectId||e.to===root.objectId):[]
   delegate:RowLayout {
    required property var modelData
    Layout.fillWidth:true
    Label {
     Layout.fillWidth:true;elide:Text.ElideRight
     text:(editor.roadNodes.find(n=>n.id===(modelData.from===root.objectId?modelData.to:modelData.from))?.name||"")+" · "+modelData.width+" 格"
    }
    WorkbenchButton {text:"断开";onClicked:editor.creationEdit("remove",{kind:"roadEdges",id:modelData.id})}
   }
  }
 }
 component ReferenceImage: Rectangle {
  id:preview
  required property string assetId
  required property string version
  property string url:""
  Layout.preferredWidth:88; Layout.preferredHeight:52
  color:Theme.field; radius:Theme.radius; border.color:Theme.border; clip:true
  function request() {
   url = visible && assetId && version ? editor.requestStructureThumbnail(assetId, version) : ""
  }
  onAssetIdChanged:{url="";Qt.callLater(request)}
  onVersionChanged:{url="";Qt.callLater(request)}
  onVisibleChanged:Qt.callLater(request)
  Component.onCompleted:Qt.callLater(request)
  Connections {
   target:editor
   function onStructureThumbnailReady(id,key,data) {
    if (id===preview.assetId && key===preview.version) preview.url=data
   }
  }
  Image {
   objectName:"referenceImage-"+preview.assetId
   anchors.fill:parent; anchors.margins:2; fillMode:Image.PreserveAspectFit
   asynchronous:true; smooth:true; mipmap:true; source:preview.url
  }
  Label {anchors.centerIn:parent;visible:!preview.url;text:preview.version?"…":"—";color:Theme.muted}
 }
 RowLayout {
  id:reference
  objectName:"creationAssetReference"
  readonly property bool range:root.objectKind==="volumes"
  visible:range||root.objectKind==="presets"
  Layout.fillWidth:true;Layout.leftMargin:12;Layout.rightMargin:12;spacing:9
  ReferenceImage {
   assetId:(reference.range?root.detailsData.graphId:root.detailsData.assetId)||""
   version:root.detailsData.referenceKey||""
  }
  ColumnLayout {
   Layout.fillWidth:true;Layout.minimumWidth:0;spacing:4
   Label {text:reference.range?(root.detailsData.surfaceMaterial?"地表材质":"散布图"):"结构资产";color:Theme.secondary}
   WorkbenchComboBox {
    visible:reference.range;Layout.fillWidth:true;Layout.minimumWidth:0
    model:visible?editor.pcgGraphs:[];textRole:"name";valueRole:"id"
    currentIndex:model.findIndex(g=>g.id===root.detailsData.graphId)
    onActivated:root.patch("graphId",currentValue)
    ToolTip.text:displayText;ToolTip.visible:hovered&&contentItem.truncated
   }
   Label {
    visible:!reference.range;Layout.fillWidth:true;Layout.minimumWidth:0
    text:root.detailsData.referenceName||root.detailsData.assetId||"";elide:Text.ElideRight
    HoverHandler {id:assetHover}
    ToolTip.text:text;ToolTip.visible:truncated&&assetHover.hovered
   }
  }
 }
 Repeater {
  model:root.objectKind==="volumes"?[{key:"min",name:"范围下界"},{key:"max",name:"范围上界"},{key:"rotation",name:"旋转（度）"}]:root.objectKind==="presets"?[{key:"position",name:"位移"},{key:"rotation",name:"旋转（Y 轴90°步进）"},{key:"scale",name:"整数缩放 / 负值镜像"}]:root.objectKind==="roadNodes"?[{key:"position",name:"节点位置"}]:[]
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
  Label{text:"过渡宽度（格）"}
  WorkbenchSpinBox {objectName:"creation_transition";from:0;to:4096;value:{root.valueEpoch;return root.detailsData.transition||0}
   onScrubStarted:root.beginParameter();onScrubFinished:function(cancelled){root.finishParameter(cancelled)};onValueModified:root.patch("transition",value,scrubbing)}
  Label{text:"实例参数覆盖";font.bold:true}
  Repeater {model:root.parameterSpecs
   delegate:RowLayout {required property var modelData;Layout.fillWidth:true;Label{text:modelData.parameters.name||"参数";Layout.fillWidth:true}
    WorkbenchSpinBox{objectName:"creation_override_"+modelData.parameters.name;onScrubStarted:root.beginParameter();onScrubFinished:function(cancelled){root.finishParameter(cancelled)};from:-100000000;to:100000000;value:Math.round(((root.detailsData.overrides||{})[modelData.parameters.name]===undefined?modelData.parameters.default:(root.detailsData.overrides||{})[modelData.parameters.name])*1000);textFromValue:function(v){return String(v/1000)};valueFromText:function(t){return Math.round(Number(t)*1000)};stepSize:100;onValueModified:{let p=Object.assign({},root.detailsData.overrides||{});p[modelData.parameters.name]=value/1000;root.patch("overrides",p,scrubbing)}}
   }
  }
  Label{text:"随机种子"}
  WorkbenchSpinBox {objectName:"creation_seed";from:0;to:1000000;value:{root.valueEpoch;return root.detailsData.seed===undefined?1:root.detailsData.seed}
   onScrubStarted:root.beginParameter();onScrubFinished:function(cancelled){root.finishParameter(cancelled)};onValueModified:root.patch("seed",value,scrubbing)}
  Label{text:"绑定地貌实例（空为独立范围）";color:Theme.secondary}
  RowLayout {
   Layout.fillWidth:true;spacing:9
   ReferenceImage {
    visible:assetId!==""
    assetId:root.detailsData.sourceId||""
    version:root.detailsData.terrainKey||""
   }
   WorkbenchComboBox {
    Layout.fillWidth:true;Layout.minimumWidth:0
    model:[{id:"",name:"独立范围"}].concat(editor.sceneNodes.filter(n=>n.kind==="heightmap"))
    textRole:"name";valueRole:"id";currentIndex:model.findIndex(n=>n.id===(root.detailsData.sourceId||""))
    onActivated:root.patch("sourceId",currentValue)
   }
  }
  WorkbenchCheckBox {text:"仅实际贡献区域";checked:root.detailsData.contributionOnly!==false;onToggled:root.patch("contributionOnly",checked)}
 }
 WorkbenchButton {objectName:"storePcgAsset";Layout.margins:12;text:"将范围加入资产库";visible:root.objectKind==="volumes";onClicked:editor.storePcgAsset(root.detailsData.id)}
 Label {visible:root.objectKind==="volumes";text:"资产保留节点图、依赖、尺寸、过渡和参数。跨工程时解除地貌绑定；从资产库拖入后可重新绑定。";Layout.fillWidth:true;Layout.margins:12;wrapMode:Text.WordWrap;color:Theme.secondary}
 WorkbenchButton {Layout.margins:12;text:"保存为资产预设…";visible:root.objectKind==="presets";onClicked:{presetFile.currentFolder=editor.dialogFolder("assetPresetSave");presetFile.open()}}
 FileDialog{id:presetFile;fileMode:FileDialog.SaveFile;nameFilters:["Worldbench资产 (*.wbasset)"];onRejected:editor.rememberDialogFolder("assetPresetSave",currentFolder,true);onAccepted:{editor.rememberDialogFolder("assetPresetSave",selectedFile);editor.saveAssetPreset(root.detailsData.id,selectedFile)}}
 WorkbenchButton {Layout.margins:12;text:"删除此对象";onClicked:editor.creationEdit("remove",{kind:root.detailsData.kind,id:root.detailsData.id})}
}
