import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Theme.js" as Theme
Rectangle {
 id:root;objectName:"partitionMap";color:"#181d23";focus:true
 signal closeRequested()
 property var regions:editor.mapLayout.regions||[]
 property var selected:[]
 property var first:regions.find(r=>r.id===selected[0])
 property real zoom:1
 property real cx:0
 property real cz:0
 property var draft:null
 property string message:""
 property bool drawing:false
 property var pending:null
 function fitView(){
  let l=Infinity,r=-Infinity,t=Infinity,b=-Infinity
  for(let p of regions){l=Math.min(l,p.x);r=Math.max(r,p.x+p.width);t=Math.min(t,p.z);b=Math.max(b,p.z+p.depth)}
  cx=(l+r)/2;cz=(t+b)/2
  zoom=Math.min(Math.max(10,canvas.width-130)/(r-l),Math.max(10,canvas.height-130)/(b-t))
 }
 function valid(a,b){return a.x<b.x+b.width && a.z<b.z+b.depth && b.x<a.x+a.width && b.z<a.z+a.depth}
 function commit(list,extra){
  let map=Object.assign({},editor.mapLayout,extra||{},{regions:list})
  message=""
  if(!editor.updateMapLayout(map))message=qsTr("请检查分区大小、重叠和编辑状态")
 }
 function add(x,z,w,d){
  let p={id:"r-"+Date.now()+"-"+Math.floor(Math.random()*100000),name:qsTr("分区 ")+(regions.length+1),x:x,z:z,width:w,depth:d,extend:true,unloaded:false}
  if(regions.some(r=>valid(r,p))){message=qsTr("分区范围重叠，请改选空白区域");return}
  selected=[p.id];commit(regions.concat([p]))
 }
 function modify(changes){commit(regions.map(p=>selected.includes(p.id)?Object.assign({},p,changes):p))}
 function resizeApply(){
  const w=rw.value,d=rd.value,dx=rx.value-first.x,dz=rz.value-first.z
  const list=regions.map(p=>selected.includes(p.id)?Object.assign({},p,{x:p.x+dx,z:p.z+dz},selected.length===1?{width:w,depth:d,name:rn.text.trim()||p.name}:{}):p)
  if(selected.length===1 && (w!==first.width || d!==first.depth)){pending=list;confirm.open()}
  else commit(list)
 }
 function inspect(){
  if(first){rn.text=first.name;rx.value=first.x;rz.value=first.z;rw.value=first.width;rd.value=first.depth}
  canvas.requestPaint()
 }
 onFirstChanged:if(completed)inspect()
 property bool completed:false
 onSelectedChanged:canvas.requestPaint()
 onRegionsChanged:if(completed)canvas.requestPaint()
 onZoomChanged:canvas.requestPaint()
 onCxChanged:canvas.requestPaint()
 onCzChanged:canvas.requestPaint()
 onDraftChanged:canvas.requestPaint()
 Component.onCompleted:{completed=true;Qt.callLater(fitView)}
 Connections{
  target:editor
  function onMapChangeFinished(ok){if(ok){root.inspect();canvas.requestPaint()}else root.message=qsTr("修改未应用")}
 }
 Dialog{
  id:confirm;width:Math.min(root.width-40,440);anchors.centerIn:parent;modal:true;title:qsTr("确认修改分区")
  standardButtons:Dialog.Ok|Dialog.Cancel
  Label{width:confirm.availableWidth;wrapMode:Text.Wrap;text:qsTr("超出新边界的绘制内容将被裁剪。继续吗？")}
  onAccepted:root.commit(root.pending)
 }
 MouseArea{anchors.fill:parent;acceptedButtons:Qt.AllButtons;onWheel:w=>w.accepted=true}
 RowLayout{
  anchors.fill:parent;spacing:0
  Rectangle{
   color:Theme.panel;Layout.preferredWidth:248;Layout.fillHeight:true
   WorkbenchScrollView{
    id:sc;anchors.fill:parent;anchors.margins:12;contentWidth:availableWidth;clip:true
    ColumnLayout{
     width:sc.availableWidth;spacing:9;enabled:!editor.mapBusy
     RowLayout{
      Label{text:qsTr("分区");font.bold:true;font.pixelSize:17;Layout.fillWidth:true}
      WorkbenchButton{objectName:"returnFromPartitions";text:qsTr("返回场景");onClicked:root.closeRequested()}
     }
     RowLayout{
      WorkbenchButton{text:qsTr("选择");checked:!root.drawing;onClicked:root.drawing=false;Layout.fillWidth:true}
      WorkbenchButton{text:qsTr("拖框新建");checked:root.drawing;objectName:"partitionDraw";onClicked:root.drawing=true;Layout.fillWidth:true}
     }
     WorkbenchButton{text:qsTr("显示全部分区");onClicked:root.fitView();Layout.fillWidth:true}
     WorkbenchCheckBox{id:snap;text:qsTr("邻区吸附");checked:true}
     Label{color:Theme.muted;text:qsTr("16 格网格 · Alt 暂停吸附\n右键平移 · 滚轮缩放 · Shift 多选");wrapMode:Text.WordWrap;Layout.fillWidth:true}
     Label{text:qsTr("外围生成");color:Theme.secondary}
     WorkbenchComboBox{
      model:[qsTr("海洋"),qsTr("虚空"),qsTr("原版种子")];Layout.fillWidth:true
      currentIndex:["ocean","void","vanilla"].indexOf(editor.mapLayout.outside)
      onActivated:root.commit(root.regions,{outside:["ocean","void","vanilla"][currentIndex]})
     }
     Label{text:qsTr("世界种子");color:Theme.secondary}
     WorkbenchTextField{Layout.fillWidth:true;text:editor.mapLayout.seed64;maximumLength:20
      onEditingFinished:if(text!==editor.mapLayout.seed64)root.commit(root.regions,{seed64:text})}
     Rectangle{Layout.fillWidth:true;height:1;color:Theme.border}
     Label{color:Theme.secondary;text:root.selected.length+qsTr(" 已选 / ")+root.regions.length+qsTr(" 个分区")}
     ColumnLayout{
      visible:!!root.first;Layout.fillWidth:true;spacing:8
      WorkbenchTextField{id:rn;Layout.fillWidth:true;maximumLength:128;enabled:root.selected.length===1}
      GridLayout{
       Layout.fillWidth:true;columns:2
       Label{text:"X"}
       WorkbenchSpinBox{id:rx;from:-1000000;to:1000000;stepSize:16;Layout.fillWidth:true}
       Label{text:"Z"}
       WorkbenchSpinBox{id:rz;from:-1000000;to:1000000;stepSize:16;Layout.fillWidth:true}
       Label{text:qsTr("宽")}
       WorkbenchSpinBox{id:rw;from:16;to:16384;stepSize:16;enabled:root.selected.length===1;Layout.fillWidth:true}
       Label{text:qsTr("长")}
       WorkbenchSpinBox{id:rd;from:16;to:16384;stepSize:16;enabled:root.selected.length===1;Layout.fillWidth:true}
      }
      WorkbenchButton{text:qsTr("应用位置与尺寸");Layout.fillWidth:true;onClicked:root.resizeApply()}
      WorkbenchCheckBox{text:qsTr("接收邻区地形延伸");checked:root.first?.extend!==false;onToggled:root.modify({extend:checked})}
      WorkbenchButton{text:root.first?.unloaded?qsTr("加载分区"):qsTr("卸载分区");Layout.fillWidth:true;onClicked:root.modify({unloaded:!root.first.unloaded})}
      WorkbenchButton{text:qsTr("移除所选分区");Layout.fillWidth:true;enabled:root.selected.length<root.regions.length
       onClicked:{root.pending=root.regions.filter(p=>!root.selected.includes(p.id));confirm.open()}}
     }
    }
   }
  }
  Item{
   id:surface;Layout.fillWidth:true;Layout.fillHeight:true;clip:true
   Canvas{
    id:canvas;anchors.fill:parent
    function px(x){return (x-root.cx)*root.zoom+width/2}
    function py(z){return (z-root.cz)*root.zoom+height/2}
    onPaint:{
     let c=getContext("2d");c.reset()
     const step=16*Math.pow(2,Math.max(0,Math.ceil(Math.log(22/(16*root.zoom))/Math.LN2)))
     const grid=step*root.zoom
     c.lineWidth=1;c.strokeStyle="#2c3540";c.beginPath()
     for(let x=px(0)%grid;x<width;x+=grid){c.moveTo(x,0);c.lineTo(x,height)}
     for(let y=py(0)%grid;y<height;y+=grid){c.moveTo(0,y);c.lineTo(width,y)}
     c.stroke()
     const selected=new Set(root.selected)
     function rect(p,live){
      let x=px(p.x),y=py(p.z),w=p.width*root.zoom,d=p.depth*root.zoom
      if(x>width||y>height||x+w<0||y+d<0)return
      let active=selected.has(p.id)
      c.fillStyle=live?"#407a94bb":p.unloaded?"#37393a":active?"#375b7c":"#294847"
      c.fillRect(x,y,w,d);c.lineWidth=active||live?2:1;c.strokeStyle=active||live?"#93c7ff":"#5c908b";c.strokeRect(x,y,w,d)
      if(w>60&&d>28){
       c.save();c.beginPath();c.rect(x+4,y+2,w-8,d-4);c.clip()
       c.fillStyle="#ecf4fa";c.font="13px sans-serif";c.fillText(p.name||qsTr("新分区"),x+9,y+20)
       if(d>48){c.fillStyle="#b7d3db";c.fillText(p.width+" × "+p.depth,x+9,y+40)}
       c.restore()
      }
     }
     for(let p of root.regions)rect(p,false)
     if(root.draft)rect(root.draft,true)
    }
   }
   MouseArea{
    anchors.fill:parent;id:mouse;acceptedButtons:Qt.AllButtons;enabled:!editor.mapBusy
    property point start
    property point pos
    property bool pan:false
    property var moving:null
    function world(m){
     let x=Math.round(((m.x-width/2)/root.zoom+root.cx)/16)*16,z=Math.round(((m.y-height/2)/root.zoom+root.cz)/16)*16
     if(snap.checked && !(m.modifiers & Qt.AltModifier)){
      let dx=Math.min(64,10/root.zoom),dz=dx
      for(let r of root.regions){
       if(moving && r.id===moving.id)continue
       for(let xx of [r.x,r.x+r.width])if(Math.abs(x-xx)<dx){dx=Math.abs(x-xx);x=xx}
       for(let zz of [r.z,r.z+r.depth])if(Math.abs(z-zz)<dz){dz=Math.abs(z-zz);z=zz}
      }
     }
     return Qt.point(x,z)
    }
    onPressed:m=>{
     root.message="";moving=null;pos=Qt.point(m.x,m.y);pan=m.button!==Qt.LeftButton
     if(pan)return
     start=world(m)
     if(!root.drawing){
      let x=(m.x-width/2)/root.zoom+root.cx,z=(m.y-height/2)/root.zoom+root.cz
      let p=root.regions.find(r=>x>=r.x && x<r.x+r.width && z>=r.z && z<r.z+r.depth)
      if(!p)root.selected=[]
      else if(m.modifiers & Qt.ShiftModifier)root.selected=root.selected.includes(p.id)?root.selected.filter(id=>id!==p.id):root.selected.concat([p.id])
      else{root.selected=[p.id];moving=p;start=world(m)}
     }
    }
    onPositionChanged:m=>{
     if(!pressed)return
     if(pan){root.cx-=(m.x-pos.x)/root.zoom;root.cz-=(m.y-pos.y)/root.zoom;pos=Qt.point(m.x,m.y);return}
     let at=world(m)
     if(root.drawing)root.draft={x:Math.min(start.x,at.x),z:Math.min(start.y,at.y),width:Math.abs(start.x-at.x),depth:Math.abs(start.y-at.y)}
     else if(moving)root.draft=Object.assign({},moving,{x:moving.x+at.x-start.x,z:moving.z+at.y-start.y})
    }
    onCanceled:{root.draft=null;moving=null}
    onReleased:{
     const p=root.draft
     root.draft=null
     if(p && p.width && p.depth){
      if(root.drawing)root.add(p.x,p.z,p.width,p.depth)
      else if(moving)root.modify({x:p.x,z:p.z})
     }
     moving=null
    }
    onWheel:w=>{
     const old=root.zoom
     root.zoom=Math.max(.003,Math.min(16,old*(w.angleDelta.y>0?1.2:1/1.2)))
     root.cx+=(w.x-width/2)*(1/old-1/root.zoom)
     root.cz+=(w.y-height/2)*(1/old-1/root.zoom)
    }
   }
   Repeater{
    model:root.first && root.selected.length===1 && !root.drawing && !root.draft?[[1,0],[-1,0],[0,1],[0,-1]]:[]
    delegate:WorkbenchButton{
     required property var modelData
     readonly property var p:root.first
     width:28;height:28;text:"+";visible:!!p;enabled:!editor.mapBusy
     x:p?canvas.px(p.x+p.width*(1+modelData[0])/2)-14:0
     y:p?canvas.py(p.z+p.depth*(1+modelData[1])/2)-14:0
     onClicked:root.add(p.x+p.width*modelData[0],p.z+p.depth*modelData[1],p.width,p.depth)
    }
   }
   Label{
    anchors.bottom:parent.bottom;anchors.left:parent.left;anchors.margins:12;padding:8
    background:Rectangle{color:"#dc14181d";radius:4}
    text:editor.mapBusy?qsTr("正在更新分区…"):root.message || (root.draft?root.draft.width+" × "+root.draft.depth+"   ":"")+qsTr("顶视图   X →   Z ↓")
    color:root.message?Theme.warning:Theme.text
   }
  }
 }
}