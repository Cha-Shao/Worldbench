import QtQuick
import QtQuick.Controls
import "Theme.js" as Theme
Item {
 id:root
 required property var viewport
 DropArea {anchors.fill:parent;keys:["worldbench-asset","application/x-worldbench-asset"];onDropped:function(drop){let id=drop.source&&drop.source.assetId?drop.source.assetId:drop.getDataAsString("application/x-worldbench-asset");if(id){viewport.dropAsset(id,drop.x,drop.y);drop.acceptProposedAction()}}}
 Label {anchors.top:parent.top;anchors.topMargin:50;anchors.horizontalCenter:parent.horizontalCenter;visible:!!editor.placementAsset;text:editor.roadPlacement?"点击地表放置道路节点 · Esc 结束":"点击地表放置资产 · Esc 取消";color:"#ddf2e9";padding:8;background:Rectangle{color:"#d0344b4b";radius:4}}
 // Ports sit clear of the transform origin. A single grab owner survives
 // projection changes and fresh model lists while dragging.
 readonly property var nodes:viewport.showInstanceIcons && editor.roadNodes.length ?
     viewport.creationOverlay.filter(n=>n.kind==="road") : []
 property string origin:""
 property point tip:Qt.point(0,0)
 readonly property var first:nodes.find(n=>n.id===origin)
 function socket(p) {
  return nodes.find(n=>Math.hypot(n.x+24-p.x,n.y-24-p.y)<=10)
 }
 function target(p) {
  return nodes.find(n=>n.id!==origin && (Math.hypot(n.x-p.x,n.y-p.y)<=17 || Math.hypot(n.x+24-p.x,n.y-24-p.y)<=12))
 }
 onFirstChanged:if(!first)origin=""
 onVisibleChanged:if(!visible)origin=""
 Shortcut {sequence:"Escape";enabled:!!root.origin;onActivated:root.origin=""}
 Repeater {
  model:root.nodes
  delegate:Rectangle {
   required property var modelData
   objectName:"roadSocket_"+modelData.id
   x:modelData.x+14;y:modelData.y-34;width:20;height:20;radius:10
   border.width:1;border.color:"#96d7df"
   color:root.origin===modelData.id||root.first && root.target(root.tip)?.id===modelData.id?Theme.accent:"#213b46"
   Text {anchors.centerIn:parent;text:"+";font.pixelSize:15;color:"white"}
  }
 }
 Rectangle {
  visible:!!root.first
  readonly property var end:root.target(root.tip)
  x:root.first?root.first.x+24:0;y:root.first?root.first.y-24:0
  readonly property real dx:(end?end.x:root.tip.x)-x
  readonly property real dy:(end?end.y:root.tip.y)-y
  transformOrigin:Item.Left;rotation:Math.atan2(dy,dx)*180/Math.PI
  width:Math.hypot(dx,dy);height:2;color:end?"#86e3b0":"#62bbec"
 }
 MouseArea {
  anchors.fill:parent;acceptedButtons:Qt.LeftButton;enabled:root.nodes.length>0
  hoverEnabled:true;preventStealing:true
  cursorShape:root.origin?Qt.CrossCursor:root.socket(Qt.point(mouseX,mouseY))?Qt.PointingHandCursor:Qt.ArrowCursor
  onPressed:function(mouse){
   const port=root.socket(mouse)
   if(!port || editor.commandBusy || (mouse.modifiers&Qt.AltModifier)){mouse.accepted=false;return}
   root.tip=Qt.point(mouse.x,mouse.y);root.origin=port.id
  }
  onPositionChanged:function(mouse){if(root.origin)root.tip=Qt.point(mouse.x,mouse.y)}
  onCanceled:root.origin=""
  onReleased:function(mouse){
   const from=root.origin,to=root.target(mouse)
   root.origin=""
   if(from && to)editor.connectRoadNodes(from,to.id,5)
  }
 }
}
