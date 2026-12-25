import "Theme.js" as Theme
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
Pane {
 padding:0
 background:Rectangle { color:Theme.panel }
 palette.window:Theme.panel; palette.windowText:Theme.text
 palette.base:Theme.field; palette.text:Theme.text
 palette.button:Theme.raised; palette.buttonText:Theme.text
 palette.highlight:Theme.selection; palette.highlightedText:Theme.text
 palette.placeholderText:Theme.muted
 property size kddockwidgets_min_size:Qt.size(280,400)
 SplitView {
  anchors.fill:parent;orientation:Qt.Vertical
  ColumnLayout {
   objectName:"sceneOutliner"
   SplitView.preferredHeight:250;SplitView.minimumHeight:120;spacing:2
   RowLayout{Layout.fillWidth:true;Layout.margins:8
    Label{text:qsTr("场景大纲");font.bold:true;color:Theme.text;Layout.fillWidth:true}
    WorkbenchButton {text:qsTr("+ 全局雕刻层");onClicked:editor.addSculptLayer();enabled:!editor.assetBusy}
   }
   OutlinerList {
    id:sceneList;objectName:"sceneNodeList"
    Layout.fillWidth:true;Layout.fillHeight:true;clip:true
    // Mutate stable rows by ID instead of replacing a QVariantList on every
    // editor notification (including mesh completion), which resets scrolling.
    model:ListModel{id:sceneModel}
    property var sourceNodes:[]
    property var collapsed:({})
    function toggle(id){
     const next=Object.assign({},collapsed)
     next[id]=!next[id]
     collapsed=next
     syncNodes()
    }
    function refreshNodes(){
     sourceNodes=editor.sceneNodesSnapshot()
     syncNodes()
    }
    Connections {
     target:editor
     function onChanged(){Qt.callLater(sceneList.refreshNodes)}
    }
    Component.onCompleted:refreshNodes()
    function syncNodes(){
     const nodes=(sourceNodes||[]).filter(n=>!n.parent || !collapsed[n.parent])
     for(let i=0;i<nodes.length;++i){
      const n=nodes[i]
      const row={nodeId:String(n.id),nodeName:String(n.name),nodeKind:String(n.kind),nodeVisible:!!n.visible,nodeActive:!!n.active,nodeBasin:!!n.basin,nodeExcludeSea:!!n.excludeSea,nested:!!n.parent}
      if(i===sceneModel.count)sceneModel.append(row)
      else {
       const current=sceneModel.get(i)
       if(current.nodeId!==row.nodeId)sceneModel.set(i,row)
       else for(const key in row)if(current[key]!==row[key])sceneModel.setProperty(i,key,row[key])
      }
     }
     if(sceneModel.count>nodes.length)sceneModel.remove(nodes.length,sceneModel.count-nodes.length)
    }
    delegate:ItemDelegate{
     required property string nodeId
     required property string nodeName
     required property string nodeKind
     required property bool nodeVisible
     required property bool nodeActive
     required property bool nodeBasin
     required property bool nodeExcludeSea
     required property bool nested
     readonly property bool road:nodeKind==="road-node" || nodeKind==="road-network"
     readonly property bool group:nodeKind==="water-system" || nodeKind==="road-network"
     leftPadding:nested && (nodeKind==="water-node" || road)?28:8
     id:node;objectName:"outline_"+nodeId
     enabled:!editor.regionBusy
     width:sceneList.rowWidth;implicitHeight:30;text:nodeName;rightPadding:38;highlighted:editor.selectedNodes.includes(nodeId)
     background:Rectangle { color:parent.highlighted?Theme.selection:parent.hovered?Theme.hover:"transparent" }
     contentItem:RowLayout {
      spacing:8
      Text {visible:node.group;text:sceneList.collapsed[node.nodeId]?"▸":"▾";color:Theme.secondary}
      WorkbenchGlyph {
       visible:node.group||node.nodeKind==="water-node"||node.road;kind:node.road?"road":node.group?"river":(node.nodeExcludeSea?"excludeSea":node.nodeBasin?"lake":"river")
       ink:node.nodeVisible?(node.road?"#ebc598":"#89cde5"):Theme.muted;Layout.preferredWidth:16;Layout.preferredHeight:16
      }
      Canvas {
       property string glyphKind:node.nodeKind
       property bool glyphActive:node.nodeActive
       onGlyphKindChanged:requestPaint()
       onGlyphActiveChanged:requestPaint()
       visible:!node.group && node.nodeKind!=="water-node" && !node.road
       Layout.preferredWidth:16;Layout.preferredHeight:16
       onPaint:{let c=getContext("2d");c.reset();c.strokeStyle=node.nodeKind==="environment"?Theme.warning:node.nodeActive?Theme.accent:Theme.secondary;c.lineWidth=1.2;c.beginPath();if(node.nodeKind==="environment"){c.arc(8,8,4,0,Math.PI*2);c.moveTo(8,0);c.lineTo(8,2);c.moveTo(8,14);c.lineTo(8,16)}else if(node.nodeKind==="heightmap"||node.nodeKind==="layer"){c.moveTo(1,13);c.lineTo(6,3);c.lineTo(10,10);c.lineTo(13,7);c.lineTo(16,13);c.closePath()}else{c.rect(2,2,12,12);c.moveTo(2,6);c.lineTo(14,6)}c.stroke()}
      }
      Text{text:node.nodeName;Layout.fillWidth:true;elide:Text.ElideRight;color:node.nodeVisible?Theme.text:Theme.muted;font.pixelSize:12}
     }
     MouseArea {
      anchors.fill: parent
      anchors.rightMargin: 32
      onPressed: sceneList.cancelFlick()
      onClicked: mouse => node.group && mouse.x<28?sceneList.toggle(node.nodeId):editor.selectSceneNode(node.nodeId, !!(mouse.modifiers & Qt.ShiftModifier))
     }
     onClicked:editor.selectedNode=nodeId
     WorkbenchButton {
      id:eyeButton
      objectName:"eye_"+node.nodeId
      anchors.right:parent.right;anchors.verticalCenter:parent.verticalCenter;width:30;height:28
      flat:true;leftPadding:0;rightPadding:0;topPadding:0;bottomPadding:0;enabled:!editor.assetBusy && node.nodeId!=="terrain-foundation" && node.nodeId!=="scene-sea"
      property bool shown:node.nodeVisible
      onShownChanged:eyeDrawing.requestPaint()
      contentItem:Canvas {
       id:eyeDrawing
       onPaint:{var c=getContext("2d");c.reset();c.strokeStyle=eyeButton.shown?Theme.text:Theme.muted;c.lineWidth=1.5;var x=width/2,y=height/2;c.beginPath();c.moveTo(x-9,y);c.quadraticCurveTo(x,y-10,x+9,y);c.quadraticCurveTo(x,y+10,x-9,y);c.stroke();c.beginPath();c.arc(x,y,3,0,Math.PI*2);c.stroke();if(!eyeButton.shown){c.beginPath();c.moveTo(x-10,y+9);c.lineTo(x+10,y-9);c.stroke()}}
      }
      ToolTip.visible:hovered;ToolTip.text:node.nodeKind==="environment"?(node.nodeVisible?qsTr("关闭此预览效果"):qsTr("开启此预览效果")):(node.nodeVisible?qsTr("隐藏（同时停用生成）"):qsTr("显示并启用"))
      onClicked:editor.setNodeVisible(node.nodeId,!node.nodeVisible)
     }
    }
   }
  }
  WorkbenchScrollView {
   id:details;objectName:"sceneDetailsScroll"
   SplitView.fillHeight:true;SplitView.minimumHeight:200;clip:true;contentWidth:availableWidth
   ColumnLayout {
    width:details.availableWidth;spacing:12
    property var selectedLayer:editor.layerDetails
    ColumnLayout {
     Layout.fillWidth:true;Layout.margins:10;spacing:8
     readonly property bool sea:editor.selectedNode==="scene-sea"
     visible:sea || editor.selectedNode==="terrain-foundation"
     Label{text:parent.sea?qsTr("海面高度 · Y"):qsTr("地壳厚度 · 格");font.bold:true;color:Theme.text}
     WorkbenchSpinBox {
      objectName:"sceneVerticalValue";Layout.fillWidth:true
      from:parent.sea?-64:1;to:parent.sea?319:382;editable:true
      enabled:!editor.commandBusy && !editor.exportBusy
      value:parent.sea?editor.seaLevel:editor.crustThickness
      function commitValue(cancelled){
       if(!cancelled){
        if(parent.sea)editor.setSeaLevel(value)
        else editor.setCrustThickness(value,moveContents.checked)
       }
       value=Qt.binding(()=>parent.sea?editor.seaLevel:editor.crustThickness)
      }
      onValueModified:if(!scrubbing)commitValue(false)
      onScrubFinished:cancelled=>commitValue(cancelled)
     }
     WorkbenchCheckBox{id:moveContents;visible:!parent.sea;checked:true;text:qsTr("数值调整时同步移动地形和实例")}
     Label{Layout.fillWidth:true;wrapMode:Text.WordWrap;color:Theme.secondary;text:parent.sea?qsTr("海平面独立于河道和湖泊。"):qsTr("地表 Y = ")+(editor.crustThickness-64)+qsTr(" · 选择工具拖动绿色轴整体抬升。")}
    }
    EnvironmentPanel{Layout.fillWidth:true;visible:editor.selectedNode.indexOf("environment")===0}
    CreationDetails{Layout.fillWidth:true;visible:editor.creationDetails.valid}
    TerrainPanel{Layout.fillWidth:true;visible:editor.terrainDetails.valid}
    ColumnLayout {
    Layout.fillWidth:true;visible:editor.selectedNode!=="scene-sea" && !editor.creationDetails.valid && !editor.terrainDetails.valid && editor.selectedNode.indexOf("environment")!==0;spacing:12
    property var selectedLayer:editor.layerDetails
    readonly property bool legacyLayer:selectedLayer.id==="terrain-base-1"
    PanelHeading {
     Layout.leftMargin:12;Layout.rightMargin:8
     title:qsTr("详细信息");glyph:"terrain";helpName:"layerDetailsHelp"
     hint:parent.selectedLayer.foundation?qsTr("基础实例固定工程范围。选中后笔刷只修改基础地形，被上层遮挡时可独显检查。"):
         (parent.legacyLayer?qsTr("兼容层保留原有全局高度修改。"):qsTr("全局雕刻层的修改保存在场景坐标中。"))+qsTr("要让修改随实例变换，请在大纲选择该地形实例。")
    }
    WorkbenchTextField {readOnly:parent.selectedLayer.foundation; text:parent.selectedLayer.name;Layout.fillWidth:true;Layout.leftMargin:12;Layout.rightMargin:12;onEditingFinished:editor.renameSculptLayer(text)}
    Label{text:parent.selectedLayer.foundation?qsTr("类型   基础地形实例（固定工程范围）"):parent.legacyLayer?qsTr("类型   兼容全局雕刻层"):qsTr("类型   全局雕刻层");color:Theme.secondary;Layout.leftMargin:12}
    Label{text:qsTr("尺寸   ")+parent.selectedLayer.width+" × "+parent.selectedLayer.depth+qsTr(" 方块");color:Theme.secondary;Layout.leftMargin:12}
    Label{text:qsTr("原点   X ")+parent.selectedLayer.originX+" / Z "+parent.selectedLayer.originZ;color:Theme.secondary;Layout.leftMargin:12}
    Label{text:qsTr("高度   Y ")+parent.selectedLayer.minY+" … "+parent.selectedLayer.maxY;color:Theme.secondary;Layout.leftMargin:12}
    Label{text:qsTr("海平面   ")+parent.selectedLayer.seaLevel; color:Theme.secondary;Layout.leftMargin:12}
    Label{text:qsTr("种子   ")+parent.selectedLayer.seed; color:Theme.secondary;Layout.leftMargin:12}
    Label{text:qsTr("雕刻列   ")+parent.selectedLayer.editedColumns;color:Theme.secondary;Layout.leftMargin:12}
    WorkbenchButton {text:qsTr("移除此雕刻层");visible:parent.selectedLayer.removable;Layout.fillWidth:true;Layout.margins:12;onClicked:editor.removeSculptLayer()}
    Label{text:qsTr("体素修改   ")+parent.selectedLayer.overrideCells+qsTr(" 格");color:Theme.secondary;Layout.leftMargin:12}
    }
   }
  }
 }
}
