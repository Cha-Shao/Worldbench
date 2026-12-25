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
 Loader {
  objectName:"assetWorkspaceLoader"
  anchors.fill:parent
  sourceComponent:panel.kind==="riverProfile"?riverPage:panel.graph?graphPage:panel.kind==="terrain"?terrainPage:panel.kind==="road"?roadPage:
                  ["open","closed"].includes(panel.kind)?structurePage:null
 }
 Component {id:riverPage;RiverEditor {assetId:panel.asset.id||""}}
 Component {
  id:graphPage
  ColumnLayout {
   RowLayout {Layout.fillWidth:true;Layout.margins:8
    Label{text:panel.kind==="materialRange"?qsTr("地表材质范围预设"):panel.kind==="material"?qsTr("地表材质"):panel.kind==="range"?qsTr("PCG 范围预设"):qsTr("PCG 节点图");color:Theme.secondary}
    WorkbenchTextField {Layout.fillWidth:true;text:panel.asset.name||"";maximumLength:128
     onEditingFinished:if(text!==panel.asset.name && !editor.renameLibraryAsset(panel.asset.id,text))text=panel.asset.name
    }
    WorkbenchButton {text:qsTr("在地表放置范围");onClicked:{editor.beginPlacement(panel.asset.id);panel.placeRequested()}}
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
   Settings {id:prefs;category:"TerrainWorkspace";property int splitMode:0;property bool showInstance:true}
   readonly property real workWidth: width-(terrainControls.visible?terrainControls.width:0)
   readonly property bool horizontal:workWidth>=865 && (prefs.splitMode===1 || (prefs.splitMode===0 && workWidth>height*1.45))
   readonly property bool moving:graphView.terrainScrubbing || divider.pressed
   readonly property string target:lockResult.checked?"":graphView.detailId
   readonly property bool comparable:!!target && (graphView.graph.connections||[]).some(c=>c.toNode===target && c.toPort==="value")
   function updatePreview() {
       if(!visible || !panel.asset.id || editor.generatingTerrain)return
       const draft=graphView.pendingTerrain
       const selected=graphView.node(target)
       const compare=comparable && compareInput.checked
       const useNode=selected && (selected.type!=="output_height" || compare)
       editor.previewGraphTerrain(panel.asset.id,draft || (useNode || graphView.unbuilt || overlay.currentIndex ? graphView.graph:{}),useNode?target:"",compare?divider.value:-1,moving?72:320,overlay.currentIndex,Math.round(opacitySlider.value*100))
   }
   Timer {id:preview;interval:workspace.moving?34:130;onTriggered:workspace.updatePreview()}
   function queuePreview(){if(!moving || !preview.running)preview.restart()}
   onMovingChanged:preview.restart()
   onTargetChanged:preview.restart()
   onVisibleChanged:if(visible)preview.restart()
   Connections {target:editor;function onGenerationChanged(){if(!editor.generatingTerrain)preview.restart()}}
   RowLayout {
    Layout.fillWidth:true;Layout.margins:6
    WorkbenchButton {
     objectName:"toggleTerrainControls";visible:workspace.width>=820;text:prefs.showInstance?qsTr("收起实例"):qsTr("实例信息")
     onClicked:prefs.showInstance=!prefs.showInstance
    }
    WorkbenchComboBox {objectName:"terrainLayout";model:[qsTr("自动分屏"),qsTr("左右分屏"),qsTr("上下分屏")];currentIndex:prefs.splitMode
     onActivated:prefs.splitMode=currentIndex
     Layout.preferredWidth:112
    }
    WorkbenchCheckBox {id:lockResult;text:qsTr("锁定最终输出");onToggled:preview.restart()}
    WorkbenchCheckBox {id:compareInput;visible:workspace.width>=720;enabled:workspace.comparable;text:qsTr("对比输入");onToggled:preview.restart()}
    WorkbenchSlider {id:divider;visible:workspace.comparable&&compareInput.checked;Layout.preferredWidth:100;value:.5;onMoved:workspace.queuePreview()}
    Label {text:editor.generatingTerrain?qsTr("正在构建…"):graphView.node(workspace.target)?graphView.nodeSpec(graphView.node(workspace.target)).name:qsTr("最终高度");color:Theme.secondary;Layout.fillWidth:true;elide:Text.ElideRight}
    Label {visible:workspace.width>=820;text:workspace.moving?qsTr("快速预览"):graphView.unbuilt?qsTr("中精度 · 待构建"):workspace.target?qsTr("节点预览"):qsTr("已构建");color:graphView.unbuilt?Theme.accent:Theme.secondary}
    WorkbenchComboBox {id:resolution;Layout.preferredWidth:98;model:[qsTr("原尺寸"),"512","1024","2048","4096","8192","16384"];currentIndex:3}
    WorkbenchButton {objectName:"buildTerrain";text:qsTr("构建");enabled:!!graphView.graph.id&&!editor.commandBusy&&!editor.generatingTerrain
      onClicked:editor.generateTerrain(graphView.graphId,graphView.graph,0,[0,512,1024,2048,4096,8192,16384][resolution.currentIndex])}
    WorkbenchComboBox {id:style;visible:workspace.width>1220;model:[qsTr("高山雪线"),qsTr("峡谷岩层"),qsTr("峡谷至雪岭")]}
    WorkbenchButton {text:qsTr("创建配套材质");visible:style.visible;enabled:!editor.generatingTerrain;onClicked:if(editor.createLandscapeMaterial(style.currentIndex+1))panel.assetRequested(editor.pcgGraphs[editor.pcgGraphs.length-1].id)}
   }
   SplitView {
    Layout.fillWidth:true;Layout.fillHeight:true
    WorkbenchScrollView {
     id:terrainControls;objectName:"terrainInstanceSidebar";visible:prefs.showInstance && workspace.width>=820
     SplitView.preferredWidth:278;SplitView.minimumWidth:244
     SplitView.maximumWidth:Math.max(244,Math.min(420,workspace.width-560))
     clip:true;contentWidth:availableWidth
     TerrainPanel {width:terrainControls.availableWidth;enabled:editor.selectedNode===panel.asset.id&&!editor.assetBusy&&!editor.generatingTerrain}
    }
    SplitView {
     SplitView.fillWidth:true
     orientation:workspace.horizontal?Qt.Horizontal:Qt.Vertical
     Item {
      SplitView.preferredHeight:Math.round(workspace.height*.46)
      SplitView.preferredWidth:Math.round(workspace.workWidth*.41)
      SplitView.minimumWidth:workspace.horizontal?285:0
      SplitView.minimumHeight:125
      VoxelViewport {
       id:terrainView;objectName:"terrainAssetViewport";anchors.fill:parent
       editor:panel.controller.assetInspector
       navigationSource:panel.controller.cameraController
       textureAnisotropy:panel.controller.cameraController?.textureAnisotropy ?? 8
      }
      ViewportIconButton {
       x:12;y:12;glyph:"sun";hint:qsTr("地貌光照预览");checkable:true;checked:panel.controller.assetInspector.environmentDetails.enabled
       onClicked:panel.controller.assetInspector.setEnvironment({enabled:!panel.controller.assetInspector.environmentDetails.enabled})
      }
      RowLayout {
       anchors {top:parent.top;right:parent.right;margins:10}
       WorkbenchSlider {
        id:opacitySlider;visible:overlay.currentIndex>0 && terrainView.width>275
        value:.75;Layout.preferredWidth:82;onMoved:workspace.queuePreview()
        ToolTip.visible:pressed;ToolTip.text:qsTr("叠加强度 ")+Math.round(value*100)+"%"
       }
       WorkbenchComboBox {
        id:overlay;objectName:"terrainOverlay";Layout.preferredWidth:130
        model:[qsTr("节点高度"),qsTr("叠加灰度"),qsTr("叠加伪彩色"),qsTr("表面法线"),qsTr("地形遮蔽"),qsTr("湿度与水系"),qsTr("侵蚀量"),qsTr("沉积量"),qsTr("裸岩权重"),qsTr("河岸权重")]
        onActivated:preview.restart()
       }
      }
      Rectangle {
       visible:!overlay.currentIndex && parent.height>150
       anchors {bottom:parent.bottom;left:parent.left;margins:12}
       color:"#cc17191b";radius:4;width:226;height:38
       Label {x:10;y:3;text:qsTr("低地");color:Theme.text;font.pixelSize:11}
       Label {x:95;y:3;text:qsTr("山岩");color:Theme.text;font.pixelSize:11}
       Label {x:187;y:3;text:qsTr("高峰");color:Theme.text;font.pixelSize:11}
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
      property string boundTerrain:""
      function refresh(){
          if(!terrain || !terrain.id || !visible)return
          // A pending graph also needs its inspector bound before the
          // asynchronous node preview arrives. Keep the last valid mesh
          // when editing this same graph.
          if(boundTerrain!==terrain.id || (!workspace.target && !graphView.unbuilt)) {
              if(panel.controller.showAssetPreview(terrain.id))boundTerrain=terrain.id
          }
          preview.restart()
      }
      onTerrainChanged:refresh()
      onVisibleChanged:refresh()
      Component.onCompleted:refresh()
     }
    PcgGraphEditor {
     id:graphView;SplitView.minimumWidth:workspace.horizontal?530:0;SplitView.fillWidth:workspace.horizontal;SplitView.minimumHeight:190;SplitView.fillHeight:!workspace.horizontal;terrainMode:true;graphId:panel.asset.id||""
     onPendingTerrainChanged:workspace.queuePreview()
     onFieldSignatureChanged:preview.restart()
    }
    }
   }
  }
 }
 Component {
  id:roadPage
  RowLayout {
   id:network
   spacing:1
   readonly property string styleId:panel.asset.id==="@road"?"":panel.asset.id||""
   property var style:styleId?editor.roadStyle(styleId):({})
   property bool editPattern:true
   readonly property bool painting:!!styleId && editPattern
   property var nodes:[]
   property var edges:[]
   property var nodeById:new Map()
   function refreshNetwork(){
    if(!visible)return
    style=styleId?editor.roadStyle(styleId):({})
    if(painting)return
    const current=editor.roadNodesSnapshot()
    const lookup=new Map()
    for(const n of current)lookup.set(n.id,n)
    nodeById=lookup
    nodes=current
    edges=editor.roadEdgesSnapshot()
   }
   Connections {target:editor;function onChanged(){Qt.callLater(network.refreshNetwork)}}
   Component.onCompleted:refreshNetwork()
   onVisibleChanged:if(visible)refreshNetwork()
   onStyleIdChanged:{editPattern=true;refreshNetwork()}
   onPaintingChanged:if(!painting)Qt.callLater(refreshNetwork)
   function patch(key,value) {
    if(!styleId||style[key]===value)return
    let values={};values[key]=value
    if(!editor.creationEdit("patch",{kind:"roadStyles",id:styleId,changes:values}))
     refreshNetwork()
    else style=editor.roadStyle(styleId)
   }
   function nodeName(id) {
    return nodeById.get(id)?.name||qsTr("缺失节点")
   }
   WorkbenchScrollView {
    id:roadSide
    Layout.preferredWidth:286;Layout.fillHeight:true;visible:!!network.styleId
    clip:true;contentWidth:availableWidth
    ColumnLayout {
     x:12;width:roadSide.availableWidth-26;spacing:9
     PanelHeading {
      title:qsTr("路网资产");glyph:"road"
      hint:qsTr("修改会同步到使用此资产的全部路段。缩短或收窄图案会裁去底部或右侧的格子。")
     }
     WorkbenchTextField {Layout.fillWidth:true;text:network.style.name||"";onEditingFinished:if(text!==network.style.name)editor.renameLibraryAsset(network.styleId,text)}
     RowLayout {
      Layout.fillWidth:true
      Label{text:qsTr("路面宽度（格）");Layout.fillWidth:true;color:Theme.secondary}
      WorkbenchSpinBox {
       objectName:"roadAssetWidth";from:1;to:64;value:network.style.width||5
       onValueModified:if(!scrubbing)network.patch("width",value)
       onScrubFinished:function(cancelled){if(!cancelled)network.patch("width",value)}
      }
     }
     RowLayout {
      Layout.fillWidth:true
      Label{text:qsTr("重复长度（格）");Layout.fillWidth:true;color:Theme.secondary}
      WorkbenchSpinBox {
       objectName:"roadAssetLength";from:1;to:64;value:network.style.length||1
       onValueModified:if(!scrubbing)network.patch("length",value)
       onScrubFinished:cancelled=>{if(!cancelled)network.patch("length",value)}
      }
     }
     Label {text:qsTr("默认路面");font.bold:true}
     ReferencePicker {
      objectName:"roadMaterial";Layout.fillWidth:true;selected:network.style.surface||""
      onChosen:value=>network.patch("surface",value)
     }
     ColumnLayout {
      visible:network.painting;Layout.fillWidth:true
      Label {text:qsTr("画笔材质");font.bold:true;color:Theme.accent}
      ReferencePicker {
       objectName:"roadBrush";Layout.fillWidth:true;selected:pattern.brush
       onChosen:v=>{pattern.brush=v;pattern.tool=0}
      }
      RowLayout {
       Layout.fillWidth:true
       Label {text:qsTr("铺设概率（%）");Layout.fillWidth:true;color:Theme.secondary}
       WorkbenchSpinBox {
        id:chanceBox;objectName:"roadChance";from:0;to:100;value:100
        onValueModified:pattern.tool=0
       }
      }
      Label {
       Layout.fillWidth:true;wrapMode:Text.Wrap;color:Theme.secondary
       text:qsTr("留空格保留原地表。概率越低，铺出的路面越稀疏。蓝线标记指定材质，黄线标记概率。")
      }
     }
     Rectangle {Layout.fillWidth:true;implicitHeight:1;color:Theme.border}
     WorkbenchCheckBox {
      objectName:"roadNaturalBends";text:qsTr("为路段添加额外弯曲");checked:network.style.bend>0
      onToggled:network.patch("bend",checked?8:0)
     }
     RowLayout {
      visible:network.style.bend>0;Layout.fillWidth:true
      Label {text:qsTr("最大偏移（格）");Layout.fillWidth:true;color:Theme.secondary}
      WorkbenchSpinBox {
       objectName:"roadBend";from:1;to:128;value:network.style.bend||8
       onValueModified:if(!scrubbing)network.patch("bend",value)
       onScrubFinished:cancelled=>{if(!cancelled)network.patch("bend",value)}
      }
     }
     RowLayout {
      Layout.fillWidth:true
      Label {text:qsTr("种子");Layout.fillWidth:true;color:Theme.secondary}
      WorkbenchSpinBox {
       objectName:"roadBendSeed";from:0;to:999999;value:network.style.bendSeed??42
       onValueModified:if(!scrubbing)network.patch("bendSeed",value)
       onScrubFinished:cancelled=>{if(!cancelled)network.patch("bendSeed",value)}
      }
      WorkbenchButton {text:qsTr("换一组");onClicked:network.patch("bendSeed",(network.style.bendSeed+1+Math.floor(Math.random()*999999))%1000000)}
     }
     Item {implicitHeight:12}
    }
   }
   ColumnLayout {
    Layout.fillWidth:true;Layout.fillHeight:true
    RowLayout {Layout.fillWidth:true;Layout.margins:12
     WorkbenchButton {
      visible:!!network.styleId;objectName:"roadPatternTab";text:qsTr("平面采样");checked:network.painting
      onClicked:network.editPattern=true
     }
     WorkbenchButton {
      visible:!!network.styleId;objectName:"roadEdgesTab";text:qsTr("已铺路段");checked:!network.painting
      onClicked:network.editPattern=false
     }
     Item {Layout.fillWidth:true}
     WorkbenchButton {
      objectName:"placeRoadNode";text:qsTr("在场景放置节点")
      onClicked:{editor.beginPlacement(network.styleId||"@road");panel.placeRequested()}
     }
     HelpIcon {
      hint:qsTr("把路网资产拖到地表，再从节点旁的 ＋ 拖到终点或地面。选中节点可设置抬升、弯曲和寻路。路段可单独改用桥梁、隧道或切填整平。")
     }
    }
    RoadPattern {
     id:pattern;visible:network.painting
     Layout.fillWidth:true;Layout.fillHeight:true;Layout.leftMargin:12;Layout.rightMargin:12
     style:network.style;controller:panel.controller;probability:chanceBox.value
     onCommitted:samples=>network.patch("samples",samples)
    }
    RowLayout {Layout.fillWidth:true;Layout.margins:12
     visible:!network.painting && from.count>0 && network.nodes.length>1
     SceneNodePicker {id:from;objectName:"roadFrom";nodes:network.nodes.filter(n=>n.enabled&&(!network.styleId||n.styleId===network.styleId));Layout.fillWidth:true;Layout.minimumWidth:0}
     Label{text:"→"}
     SceneNodePicker {id:to;objectName:"roadTo";nodes:{
      const used=new Set([from.currentValue])
      for(const e of network.edges){
       if(e.from===from.currentValue)used.add(e.to)
       if(e.to===from.currentValue)used.add(e.from)
      }
      return network.nodes.filter(n=>n.enabled&&!used.has(n.id))
     }
      Layout.fillWidth:true;Layout.minimumWidth:0}
     WorkbenchSpinBox{id:roadWidth;from:1;to:64;value:network.style.width||5;visible:!network.styleId}
     WorkbenchButton {text:qsTr("生成道路");enabled:from.currentValue!==to.currentValue&&!!to.currentValue;onClicked:editor.connectRoadNodes(from.currentValue,to.currentValue,roadWidth.value)}
    }
    ListView {
     id:roadList;visible:!network.painting
     Layout.fillWidth:true;Layout.fillHeight:true;clip:true;model:network.edges.filter(e=>!network.styleId||e.styleId===network.styleId)
     ColumnLayout {
      anchors.centerIn:parent;visible:roadList.count===0;spacing:12
      width:Math.max(0,Math.min(400,roadList.width-28))
      Row {
       Layout.alignment:Qt.AlignHCenter;spacing:4
       Repeater {
        model:3
        delegate:Row {
         required property int index
         spacing:4
         Rectangle {
          width:24;height:24;radius:12;color:"#213b46";border.color:"#96d7df"
          Text {anchors.centerIn:parent;text:"+";font.pixelSize:17;color:Theme.text}
         }
         Rectangle {visible:parent.index<2;width:48;height:2;y:11;color:"#62bbec"}
        }
       }
      }
      Label {text:qsTr("连接两个节点，铺出第一段路");font.bold:true;font.pixelSize:16;Layout.alignment:Qt.AlignHCenter}
     }
     delegate:Frame {
      required property var modelData;width:Math.max(0,ListView.view.width-14);height:edgeContent.implicitHeight+topPadding+bottomPadding+10
      readonly property var startNode:network.nodeById.get(modelData.from)
      readonly property var endNode:network.nodeById.get(modelData.to)
      readonly property bool routed:modelData.autoRoute || (modelData.followTerrain && !!(startNode?.autoRoute || endNode?.autoRoute))
      readonly property bool graded:routed || !modelData.followTerrain || !!(startNode?.lift || endNode?.lift)
      background:Rectangle{color:Theme.panel;border.color:Theme.border;radius:3}
      function patch(k,v){let c={};c[k]=v;editor.creationEdit("patch",{kind:"roadEdges",id:modelData.id,changes:c})}
      ColumnLayout {id:edgeContent;anchors.fill:parent;spacing:8
       RowLayout {Layout.fillWidth:true
        Label{text:network.nodeName(modelData.from)+" → "+network.nodeName(modelData.to);Layout.fillWidth:true;elide:Text.ElideMiddle;color:Theme.secondary}
        WorkbenchComboBox {model:[qsTr("跟随节点"),qsTr("切填整平"),qsTr("桥梁"),qsTr("隧道"),qsTr("自动选线")];currentIndex:modelData.autoRoute?4:modelData.bridge?2:modelData.tunnel?3:modelData.followTerrain?0:1;onActivated:editor.creationEdit("patch",{kind:"roadEdges",id:modelData.id,changes:{autoRoute:currentIndex===4,bridge:currentIndex===2,tunnel:currentIndex===3,followTerrain:currentIndex===0}})}
        Label{text:qsTr("宽度")}WorkbenchSpinBox{enabled:!modelData.styleId;from:1;to:64;value:modelData.width;onValueModified:patch("width",value)}
        Item{Layout.fillWidth:true}
        WorkbenchButton {
         implicitWidth:32;flat:true;ToolTip.visible:hovered;ToolTip.text:qsTr("删除路段");Accessible.name:ToolTip.text
         contentItem:Item{WorkbenchGlyph{anchors.centerIn:parent;kind:"trash"}}
         onClicked:editor.creationEdit("remove",{kind:"roadEdges",id:modelData.id})
        }
       }
       RowLayout {
        Layout.fillWidth:true
        WorkbenchButton {text:qsTr("＋ 插入节点");onClicked:editor.creationEdit("splitRoad",{id:modelData.id})}
        Label {visible:routed;text:qsTr("最大切填（格）")}
        WorkbenchSpinBox {
         visible:routed;from:0;to:64;value:modelData.maxCut
         onValueModified:if(!scrubbing)patch("maxCut",value)
         onScrubFinished:cancelled=>{if(!cancelled)patch("maxCut",value)}
        }
       }
       RowLayout {
        visible:!modelData.autoRoute;Layout.fillWidth:true
        Label {text:qsTr("弯曲偏移（格）")}
        WorkbenchSpinBox {
         from:0;to:128;value:modelData.bend
         onValueModified:if(!scrubbing)patch("bend",value)
         onScrubFinished:cancelled=>{if(!cancelled)patch("bend",value)}
        }
        Label {text:qsTr("种子")}
        WorkbenchSpinBox {
         from:0;to:999999;value:modelData.bendSeed;enabled:modelData.bend>0
         onValueModified:if(!scrubbing)patch("bendSeed",value)
         onScrubFinished:cancelled=>{if(!cancelled)patch("bendSeed",value)}
        }
       }
       RowLayout {
        Layout.fillWidth:true;visible:graded
        Label{text:qsTr("最大坡度°")}
        WorkbenchSpinBox {
         from:1;to:80;value:modelData.maxSlope
         onValueModified:if(!scrubbing)patch("maxSlope",value)
         onScrubFinished:cancelled=>{if(!cancelled)patch("maxSlope",value)}
        }
        Label{visible:modelData.tunnel;text:qsTr("隧道净高")}
        WorkbenchSpinBox{visible:modelData.tunnel;from:2;to:32;value:modelData.clearance;onValueModified:patch("clearance",value)}
       }
       RowLayout {Layout.fillWidth:true;Label{text:qsTr("路面方块")}ReferencePicker {enabled:!modelData.styleId;Layout.fillWidth:true;selected:modelData.surface;onChosen:v=>patch("surface",v)}WorkbenchCheckBox {text:qsTr("启用");checked:modelData.enabled;onToggled:patch("enabled",checked)}}
      }
     }
     ScrollBar.vertical: WorkbenchScrollBar {}
    }
   }
 }
 }
}
