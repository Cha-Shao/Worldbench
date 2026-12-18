import "Theme.js" as Theme
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore
import Worldbench 1.0

Pane {
 id:panel;objectName:"creationPanel";padding:0
 property var controller:editor
 property var asset:({})
 readonly property string kind:asset.kind || ""
 readonly property bool rangePreset:kind==="range" || kind==="materialRange"
 readonly property bool graph:rangePreset || ["graph","material"].includes(kind)
 signal placeRequested()
 signal assetRequested(string id)
 background:Rectangle{color:Theme.panel}
 ColumnLayout {
  anchors.fill:parent;spacing:0
  Label{Layout.fillWidth:true;Layout.margins:8;visible:(editor.creationState.diagnostics||[]).length>0;text:(editor.creationState.diagnostics||[]).join("\n");color:Theme.warning;wrapMode:Text.WordWrap}
  Loader {
   Layout.fillWidth:true;Layout.fillHeight:true
   sourceComponent:panel.graph?graphPage:panel.kind==="terrain"?terrainPage:panel.kind==="road"?roadPage:
                   ["open","closed"].includes(panel.kind)?structurePage:null
  }
 }
 Component {
  id:graphPage
  ColumnLayout {
   RowLayout {Layout.fillWidth:true;Layout.margins:8
    Label{text:panel.kind==="materialRange"?"地表材质范围预设":panel.kind==="material"?"地表材质":panel.kind==="range"?"PCG 范围预设":"PCG 节点图";color:Theme.secondary}
    WorkbenchTextField {Layout.fillWidth:true;text:panel.asset.name||"";maximumLength:128
     onEditingFinished:if(text!==panel.asset.name && !editor.renameLibraryAsset(panel.asset.id,text))text=panel.asset.name
    }
    WorkbenchButton {text:"在地表放置范围";onClicked:{editor.beginPlacement(panel.asset.id);panel.placeRequested()}}
   }
   PcgGraphEditor {Layout.fillWidth:true;Layout.fillHeight:true;graphId:panel.asset.id||"";rangePreset:panel.rangePreset;onGraphImported:id=>panel.assetRequested(id)}
  }
 }
 Component {id:structurePage;AssetEditor {assetId:panel.asset.id||"";kind:panel.kind;onPlaceRequested:panel.placeRequested()}}
 Component {
  id:terrainPage
  ColumnLayout {
   id:workspace
   spacing:0
   Settings {id:prefs;category:"TerrainWorkspace";property int splitMode:0}
   readonly property bool horizontal:width>=1130 && (prefs.splitMode===1 || (prefs.splitMode===0 && width>height*1.75))
   readonly property bool moving:graphView.terrainScrubbing || divider.pressed
   readonly property string target:lockResult.checked?"":graphView.detailId
   readonly property bool comparable:!!target && (graphView.graph.connections||[]).some(c=>c.toNode===target && c.toPort==="value")
   function updatePreview() {
       if(!visible || !panel.asset.id || editor.generatingTerrain)return
       const draft=graphView.pendingTerrain
       const selected=graphView.node(target)
       const compare=comparable && compareInput.checked
       const useNode=selected && (selected.type!=="output_height" || compare)
       editor.previewGraphTerrain(panel.asset.id,draft || (useNode || graphView.unbuilt ? graphView.graph:{}),useNode?target:"",compare?divider.value:-1,moving?72:320)
   }
   Timer {id:preview;interval:workspace.moving?34:130;onTriggered:workspace.updatePreview()}
   function queuePreview(){if(!moving || !preview.running)preview.restart()}
   onMovingChanged:preview.restart()
   onTargetChanged:preview.restart()
   onVisibleChanged:if(visible)preview.restart()
   Connections {target:editor;function onGenerationChanged(){if(!editor.generatingTerrain)preview.restart()}}
   RowLayout {
    Layout.fillWidth:true;Layout.margins:6
    WorkbenchComboBox {objectName:"terrainLayout";model:["自动分屏","左右分屏","上下分屏"];currentIndex:prefs.splitMode
     onActivated:prefs.splitMode=currentIndex
     Layout.preferredWidth:112
    }
    WorkbenchCheckBox {id:lockResult;text:"锁定最终输出";onToggled:preview.restart()}
    WorkbenchCheckBox {id:compareInput;enabled:workspace.comparable;text:"对比输入";onToggled:preview.restart()}
    Slider {id:divider;visible:workspace.comparable&&compareInput.checked;Layout.preferredWidth:100;value:.5;onMoved:workspace.queuePreview()}
    Label {text:editor.generatingTerrain?"正在构建…":graphView.node(workspace.target)?graphView.spec(graphView.node(workspace.target).type).name:"最终高度";color:Theme.secondary;Layout.fillWidth:true;elide:Text.ElideRight}
    Label {text:workspace.moving?"快速预览":graphView.unbuilt?"中精度 · 待构建":workspace.target?"节点预览":"已构建";color:graphView.unbuilt?Theme.accent:Theme.secondary}
    WorkbenchComboBox {id:resolution;Layout.preferredWidth:98;model:["原尺寸","512","1024","2048","4096","8192","16384"];currentIndex:3}
    WorkbenchButton {objectName:"buildTerrain";text:"构建";enabled:!!graphView.graph.id&&!editor.commandBusy&&!editor.generatingTerrain
      onClicked:editor.generateTerrain(graphView.graphId,graphView.graph,0,[0,512,1024,2048,4096,8192,16384][resolution.currentIndex])}
    WorkbenchComboBox {id:style;visible:workspace.width>1080;model:["高山雪线","峡谷岩层","峡谷至雪岭"]}
    WorkbenchButton {text:"创建配套材质";visible:style.visible;enabled:!editor.generatingTerrain;onClicked:if(editor.createLandscapeMaterial(style.currentIndex+1))panel.assetRequested(editor.pcgGraphs[editor.pcgGraphs.length-1].id)}
   }
   SplitView {
    Layout.fillWidth:true;Layout.fillHeight:true
    orientation:workspace.horizontal?Qt.Horizontal:Qt.Vertical
    SplitView {
     SplitView.preferredHeight:Math.round(workspace.height*.46)
     SplitView.preferredWidth:Math.round(workspace.width*.46)
     SplitView.minimumWidth:workspace.horizontal?470:0
     SplitView.minimumHeight:125
     Item {
      SplitView.fillWidth:true
      VoxelViewport {id:terrainView;objectName:"terrainAssetViewport";textureAnisotropy:panel.controller.cameraController?.textureAnisotropy ?? 8;anchors.fill:parent;editor:panel.controller.assetInspector}
      ViewportIconButton {
       x:12;y:12;glyph:"sun";hint:"地貌光照预览";checkable:true;checked:panel.controller.assetInspector.environmentDetails.enabled
       onClicked:panel.controller.assetInspector.setEnvironment({enabled:!panel.controller.assetInspector.environmentDetails.enabled})
      }
      Rectangle {
       anchors {bottom:parent.bottom;left:parent.left;margins:12}
       color:"#cc17191b";radius:4;width:226;height:38
       Label {x:10;y:3;text:"低地";color:Theme.text;font.pixelSize:11}
       Label {x:95;y:3;text:"山岩";color:Theme.text;font.pixelSize:11}
       Label {x:187;y:3;text:"高峰";color:Theme.text;font.pixelSize:11}
       Rectangle {x:10;y:23;width:206;height:6;gradient:Gradient {
        orientation:Gradient.Horizontal
        GradientStop{position:0;color:"#1f5254"}
        GradientStop{position:.25;color:"#628f50"}
        GradientStop{position:.5;color:"#b09c66"}
        GradientStop{position:.7;color:"#807670"}
        GradientStop{position:1;color:"#f5faff"}
       }}
      }
      property var terrain:panel.asset
      function refresh(){
          if(!terrain || !terrain.id || !visible)return
          if(!workspace.target)panel.controller.showAssetPreview(terrain.id)
          preview.restart()
      }
      onTerrainChanged:refresh()
      onVisibleChanged:refresh()
      Component.onCompleted:refresh()
     }
     WorkbenchScrollView {
       id:terrainControls;SplitView.preferredWidth:285;clip:true;contentWidth:availableWidth
       TerrainPanel {width:terrainControls.availableWidth;enabled:editor.selectedNode===panel.asset.id&&!editor.assetBusy&&!editor.generatingTerrain}
     }
    }
    PcgGraphEditor {
     id:graphView;SplitView.minimumWidth:workspace.horizontal?530:0;SplitView.fillWidth:workspace.horizontal;SplitView.minimumHeight:190;SplitView.fillHeight:!workspace.horizontal;terrainMode:true;graphId:panel.asset.id||""
     onPendingTerrainChanged:workspace.queuePreview()
     onFieldSignatureChanged:preview.restart()
    }
   }
  }
 }
 Component {
  id:roadPage
   ColumnLayout {
    RowLayout {Layout.fillWidth:true;Layout.margins:12
     WorkbenchButton {text:"在地表添加节点";onClicked:{editor.beginPlacement("@road");panel.placeRequested()}}
     Label{text:"按 Esc 结束放置；指定两个节点生成连接。";color:Theme.secondary;Layout.fillWidth:true}
    }
    RowLayout {Layout.fillWidth:true;Layout.margins:12
     WorkbenchComboBox {id:from;model:editor.roadNodes;textRole:"name";valueRole:"id";Layout.fillWidth:true}
     Label{text:"→"}
     WorkbenchComboBox {id:to;model:editor.roadNodes;textRole:"name";valueRole:"id";Layout.fillWidth:true}
     WorkbenchSpinBox{id:roadWidth;from:1;to:64;value:5}
     WorkbenchButton {text:"生成道路";enabled:from.currentValue!==to.currentValue&&!!to.currentValue;onClicked:editor.connectRoadNodes(from.currentValue,to.currentValue,roadWidth.value)}
    }
    ListView {
     Layout.fillWidth:true;Layout.fillHeight:true;clip:true;model:editor.roadEdges
     delegate:Frame {
      required property var modelData;width:ListView.view.width;height:110
      function patch(k,v){let c={};c[k]=v;editor.creationEdit("patch",{kind:"roadEdges",id:modelData.id,changes:c})}
      ColumnLayout {anchors.fill:parent
       RowLayout {Layout.fillWidth:true
        Label{text:modelData.from.slice(-6)+" → "+modelData.to.slice(-6);Layout.preferredWidth:140;color:Theme.secondary}
        WorkbenchComboBox {model:["贴地切填","桥梁","隧道"];currentIndex:modelData.bridge?1:modelData.tunnel?2:0;onActivated:editor.creationEdit("patch",{kind:"roadEdges",id:modelData.id,changes:{bridge:currentIndex===1,tunnel:currentIndex===2}})}
        Label{text:"宽度"}WorkbenchSpinBox{from:1;to:64;value:modelData.width;onValueModified:patch("width",value)}
        Item{Layout.fillWidth:true}
        WorkbenchButton {text:"删除";onClicked:editor.creationEdit("remove",{kind:"roadEdges",id:modelData.id})}
       }
       RowLayout {Layout.fillWidth:true;Label{text:"最大坡度°"}WorkbenchSpinBox{from:1;to:80;value:modelData.maxSlope;onValueModified:patch("maxSlope",value)}Label{text:"隧道净高"}WorkbenchSpinBox{from:2;to:32;value:modelData.clearance;onValueModified:patch("clearance",value)}Label{text:"路面方块"}WorkbenchTextField {Layout.fillWidth:true;text:modelData.surface;onEditingFinished:patch("surface",text)}WorkbenchCheckBox {text:"启用";checked:modelData.enabled;onToggled:patch("enabled",checked)}}
      }
     }
     ScrollBar.vertical: WorkbenchScrollBar {}
    }
    Label{Layout.fillWidth:true;Layout.margins:12;wrapMode:Text.WordWrap;text:"贴地道路在地表采样并按节点高程调整坡度；桥梁保持节点高程，隧道按可调净高挖空路面上方。路口由连接覆盖区域合并。节点高程和位置可在大纲详情修改。";color:Theme.secondary}
   }
 }
}
