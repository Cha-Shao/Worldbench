import QtQuick
import QtQuick.Controls
import "Theme.js" as Theme
Item {
 id:root
 required property var viewport
 DropArea {anchors.fill:parent;keys:["worldbench-asset","application/x-worldbench-asset"];onDropped:function(drop){let id=drop.source&&drop.source.assetId?drop.source.assetId:drop.getDataAsString("application/x-worldbench-asset");if(id){viewport.dropAsset(id,drop.x,drop.y);drop.acceptProposedAction()}}}
 readonly property bool placingWater:["@water","@lake"].includes(editor.placementAsset)
 onPlacingWaterChanged:if(placingWater){viewport.showInstanceIcons=true;viewport.gizmoMode=0;viewport.forceActiveFocus()}
 Label {anchors.top:parent.top;anchors.topMargin:16;anchors.left:parent.left;anchors.leftMargin:12;visible:!!editor.placementAsset;text:root.placingWater?"点击放置"+(editor.placementAsset==="@lake"?"湖泊":"水源")+"   ·   拖动 ＋ 连接   ·   Esc 结束":editor.roadPlacement?"点击地表放置道路节点 · Esc 结束":"点击地表放置资产 · Esc 取消";color:"#ddf2e9";padding:8;background:Rectangle{color:"#d0344b4b";radius:4}}
 // Ports sit clear of the transform origin. A single grab owner survives
 // projection changes and fresh model lists while dragging.
 readonly property bool showPorts:viewport.showInstanceIcons && (editor.tool===-1 || !!editor.placementAsset)
 readonly property var nodes:showPorts && (editor.roadNodes.length || editor.waterNodes.length) ?
     viewport.creationOverlay.filter(n=>n.kind==="road"||n.kind==="water") : []
 readonly property var falls:showPorts && !editor.placementAsset && !viewport.gizmoOverlay.dragging?viewport.waterfallHandles:[]
 property var draggingFall:null
 property int fallAt:50
 function findFall(point){
  return falls.find(f=>{
   const p=f.points[f.percent-5]
   return p && Math.hypot(point.x-p.x,point.y-p.y)<=14
  })
 }
 function slideFall(point){
  let nearest=Infinity, next=fallAt
  for(let i=0;i<draggingFall.points.length;i++){
   const p=draggingFall.points[i]
   if(!p)continue
   const distance=Math.hypot(point.x-p.x,point.y-p.y)
   if(distance<nearest){nearest=distance;next=5+i}
  }
  fallAt=next
 }
 Repeater {
  model:root.falls
  delegate:Rectangle {
   id:handle
   required property var modelData
   objectName:"waterfallHandle_"+modelData.id
   readonly property bool moving:root.draggingFall?.id===modelData.id
   readonly property int at:moving?root.fallAt:modelData.percent
   readonly property point center:modelData.points[at-5]||Qt.point(-50,-50)
   x:center.x-13;y:center.y-13;width:26;height:26;radius:13
   color:moving?Theme.accent:"#153849";border.color:moving?"#ffdf77":"#ace0f4"
   WorkbenchGlyph {anchors.centerIn:parent;kind:"falls";ink:"#d7f4ff"}
   Accessible.name:"拖动瀑布位置"
   Label {
    visible:handle.moving||hover.hovered
    anchors.horizontalCenter:parent.horizontalCenter;anchors.bottom:parent.top;anchors.bottomMargin:5
    text:handle.moving?"落差位置 "+handle.at+"%":"沿河拖动瀑布 · "+handle.at+"%"
    color:Theme.text;padding:5;background:Rectangle{radius:3;color:Theme.field}
   }
   HoverHandler{id:hover;cursorShape:Qt.OpenHandCursor}
  }
 }
 property string origin:""
 property point tip:Qt.point(0,0)
 readonly property var first:nodes.find(n=>n.id===origin)
 function socket(p) {
  return nodes.find(n=>Math.hypot(n.x+24-p.x,n.y-24-p.y)<=10)
 }
 function target(p) {
  return nodes.find(n=>n.id!==origin && n.kind===first?.kind && (Math.hypot(n.x-p.x,n.y-p.y)<=17 || Math.hypot(n.x+24-p.x,n.y-24-p.y)<=12))
 }
 onFirstChanged:if(!first)origin=""
 onVisibleChanged:if(!visible){origin="";draggingFall=null}
 Shortcut {sequence:"Escape";enabled:!!root.origin||!!root.draggingFall;onActivated:{root.origin="";root.draggingFall=null}}
 Repeater {
  model:root.nodes
  delegate:Rectangle {
   required property var modelData
   objectName:modelData.kind+"Socket_"+modelData.id
   x:modelData.x+14;y:modelData.y-34;width:20;height:20;radius:10
   border.width:1;border.color:"#96d7df"
   color:root.origin===modelData.id||root.first && root.target(root.tip)?.id===modelData.id?Theme.accent:modelData.kind==="water"?"#146885":"#213b46"
   HoverHandler {cursorShape:Qt.PointingHandCursor}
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
  preventStealing:true
  cursorShape:root.draggingFall?Qt.ClosedHandCursor:root.findFall(Qt.point(mouseX,mouseY))?Qt.OpenHandCursor:root.origin?Qt.CrossCursor:root.socket(Qt.point(mouseX,mouseY))?Qt.PointingHandCursor:Qt.ArrowCursor
  onPressed:function(mouse){
   const handle=root.findFall(mouse)
   if(handle && !editor.commandBusy && !(mouse.modifiers&Qt.AltModifier)){
    root.fallAt=handle.percent;root.draggingFall=handle;return
   }
   const port=root.socket(mouse)
   if(!port || editor.commandBusy || (mouse.modifiers&Qt.AltModifier)){mouse.accepted=false;return}
   root.tip=Qt.point(mouse.x,mouse.y);root.origin=port.id
  }
  onPositionChanged:function(mouse){
   if(root.draggingFall)root.slideFall(mouse)
   else if(root.origin)root.tip=Qt.point(mouse.x,mouse.y)
  }
  onCanceled:{root.origin="";root.draggingFall=null}
  onReleased:function(mouse){
   if(root.draggingFall){
    const handle=root.draggingFall
    root.draggingFall=null
    if(root.fallAt!==handle.percent)
     editor.creationEdit("patch",{kind:"waterEdges",id:handle.id,changes:{mode:"falls",fallAt:root.fallAt}})
    return
   }
   const from=root.origin,to=root.target(mouse)
   root.origin=""
   if(from && to){
    if(to.kind==="water")editor.connectWater(from,to.id,mouse.modifiers&Qt.ShiftModifier?"falls":"auto")
    else editor.connectRoadNodes(from,to.id,5)
   }
  }
 }
}
