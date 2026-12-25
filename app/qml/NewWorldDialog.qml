import "Theme.js" as Theme
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
Dialog {
 id:dialog;objectName:"newWorldDialog"
 property bool projectCopy:false
 property bool sceneOnly:false
 property string sceneFolder:""
 readonly property int sx:mapWidth.value*nx.value
 readonly property int sz:mapDepth.value*nz.value
 readonly property bool valid:sx<=16384 && sz<=16384 && mapWidth.value%16===0 && mapDepth.value%16===0
 title:projectCopy?qsTr("另存为目录项目"):sceneOnly?qsTr("新建场景"):qsTr("新建项目")
 modal:true
 width:Math.min(parent.width-24,projectCopy?520:1020)
 height:Math.min(parent.height-24,projectCopy?340:604)
 signal projectCreated()
 function urlForPath(path){return "file:///"+encodeURI(path.replace(/\\/g,"/")).replace(/#/g,"%23").replace(/\?/g,"%3F")}
 FolderDialog {id:parentPicker;title:qsTr("选择项目父目录");onAccepted:projectParent.text=decodeURIComponent(String(selectedFolder).replace(/^file:\/\/\//,""))}
 onOpened:{
  projectParent.text=editor.defaultProjectsPath
  projectName.text=sceneOnly?qsTr("新场景"):qsTr("新项目")
  seed.text=String(Math.floor(Math.random()*2000001)-1000000)
  projectName.forceActiveFocus()
  projectName.selectAll()
  preview.requestPaint()
 }
 function submit(){
  const name=projectName.text.trim(), folder=dialog.urlForPath(projectParent.text)
  const options={nx:nx.value,nz:nz.value,outside:["ocean","void","vanilla"][outside.currentIndex],seed64:seed.text.trim()}
  const terrainSeed=Number(seed.text)%1000001
  let ok=false
  if(projectCopy)ok=editor.copyProject(folder,name)
  else if(sceneOnly)ok=editor.createProjectScene(name,sceneFolder,sx,sz,terrainSeed,baseHeight.value-64,seaLevel.value,options)
  else ok=editor.createPartitionProject(folder,name,sx,sz,terrainSeed,baseHeight.value-64,seaLevel.value,options)
  if(ok){dialog.close();if(!sceneOnly)dialog.projectCreated()}
 }
 footer:DialogButtonBox {
  WorkbenchButton{text:qsTr("取消");DialogButtonBox.buttonRole:DialogButtonBox.RejectRole;onClicked:dialog.reject()}
  WorkbenchButton{objectName:"createDirectoryProject";text:dialog.projectCopy?qsTr("保存项目副本"):dialog.sceneOnly?qsTr("创建场景"):qsTr("创建项目");enabled:!editor.commandBusy && projectName.text.trim().length>0 && (dialog.projectCopy || (dialog.valid && seed.acceptableInput));DialogButtonBox.buttonRole:DialogButtonBox.ActionRole;onClicked:dialog.submit()}
 }
 contentItem:RowLayout{
  spacing:18
  WorkbenchScrollView{
   id:form;Layout.fillHeight:true;Layout.fillWidth:true;Layout.preferredWidth:402;Layout.maximumWidth:dialog.projectCopy?520:440;contentWidth:availableWidth;clip:true
   ColumnLayout{
    width:form.availableWidth-8;spacing:10
    Label{text:dialog.sceneOnly?qsTr("场景名称"):qsTr("项目名称");color:Theme.secondary}
    WorkbenchTextField{id:projectName;objectName:"newProjectName";Layout.fillWidth:true;maximumLength:128}
    Label{text:qsTr("保存位置");visible:!dialog.sceneOnly;color:Theme.secondary}
    RowLayout{
     Layout.fillWidth:true;visible:!dialog.sceneOnly
     WorkbenchTextField{id:projectParent;objectName:"newProjectParent";Layout.fillWidth:true}
     WorkbenchButton{text:qsTr("浏览…");onClicked:parentPicker.open()}
    }
    Label{text:dialog.sceneOnly?qsTr("场景文件夹  /")+dialog.sceneFolder:projectParent.text+"/"+projectName.text;elide:Text.ElideMiddle;Layout.fillWidth:true;color:Theme.muted}
    Rectangle{Layout.fillWidth:true;height:1;color:Theme.border;visible:!dialog.projectCopy}
    GridLayout{
     visible:!dialog.projectCopy;Layout.fillWidth:true;columns:3;rowSpacing:9;columnSpacing:6
     Label{text:qsTr("分区尺寸")}
     WorkbenchComboBox{
      id:sizePreset;Layout.columnSpan:2;Layout.fillWidth:true
      model:["128 × 128","256 × 256","512 × 512","1024 × 1024",qsTr("自定义")];currentIndex:2
      onActivated:if(currentIndex<4){mapWidth.value=mapDepth.value=128<<currentIndex}
     }
     Label{text:qsTr("宽 X / 长 Z")}
     WorkbenchSpinBox{id:mapWidth;objectName:"newMapWidth";Layout.fillWidth:true;from:32;to:16384;stepSize:16;value:512;onValueModified:sizePreset.currentIndex=4}
     WorkbenchSpinBox{id:mapDepth;objectName:"newMapDepth";Layout.fillWidth:true;from:32;to:16384;stepSize:16;value:512;onValueModified:sizePreset.currentIndex=4}
     Label{text:qsTr("列数 / 行数")}
     WorkbenchSpinBox{id:nx;objectName:"partitionColumns";Layout.fillWidth:true;from:1;to:128;value:2}
     WorkbenchSpinBox{id:nz;objectName:"partitionRows";Layout.fillWidth:true;from:1;to:128;value:2}
     Label{text:qsTr("地壳厚度")}
     WorkbenchSpinBox{id:baseHeight;objectName:"crustThickness";Layout.columnSpan:2;Layout.fillWidth:true;from:1;to:382;value:88}
     Label{text:qsTr("海面高度")}
     WorkbenchSpinBox{id:seaLevel;objectName:"newSeaLevel";Layout.columnSpan:2;Layout.fillWidth:true;from:-64;to:319;value:12}
     Label{text:qsTr("外围生成")}
     WorkbenchComboBox{id:outside;objectName:"outsideGenerator";Layout.columnSpan:2;Layout.fillWidth:true;model:[qsTr("海洋 · 含海床"),qsTr("虚空"),qsTr("原版种子")]}
     Label{text:qsTr("世界种子")}
     WorkbenchTextField{id:seed;Layout.columnSpan:2;Layout.fillWidth:true;text:"2026";validator:RegularExpressionValidator{regularExpression:/-?[0-9]{1,19}/}}
    }
    Label{visible:!dialog.projectCopy;Layout.fillWidth:true;wrapMode:Text.WordWrap;color:dialog.valid?Theme.muted:Theme.warning
     text:!dialog.valid?qsTr("分区边长须为 16 的倍数，总边长上限 16384 格。"):outside.currentIndex===2?qsTr("原版区域留空，由 Minecraft 生成。边界可能有断崖。"):qsTr("初始地面平坦。创建后可在分区工具中扩展地图。")}
   }
  }
  Rectangle{
   color:"#171d24";radius:5;border.color:Theme.border;clip:true
   Layout.fillWidth:true;Layout.preferredWidth:510;Layout.fillHeight:true;visible:!dialog.projectCopy
   Column{
    anchors.left:parent.left;anchors.top:parent.top;anchors.margins:18;spacing:5
    Label{text:dialog.sx+" × "+dialog.sz+qsTr(" 格");font.pixelSize:21;font.bold:true;color:dialog.valid?Theme.text:Theme.warning}
    Label{color:Theme.secondary;text:nx.value*nz.value+qsTr(" 个分区  ·  ")+Math.ceil(dialog.sx/16)*Math.ceil(dialog.sz/16)+qsTr(" 个区块")}
   }
   Canvas {
    id:preview;objectName:"partitionPreview";anchors.fill:parent;anchors.topMargin:68;anchors.bottomMargin:60
    property real angle:0.55
    property real tilt:0.49
    property real zoom:1
    readonly property var parameters:[dialog.sx,dialog.sz,nx.value,nz.value,baseHeight.value,seaLevel.value,angle,tilt,zoom,outside.currentIndex]
    onParametersChanged:requestPaint()
    onPaint:{
     if(width<10 || height<10)return
     let c=getContext("2d");c.reset()
     const a=Math.cos(angle), b=Math.sin(angle), w=dialog.sx, d=dialog.sz
     const scale=zoom*Math.min((width-70)/(Math.abs(a)*w+Math.abs(b)*d),(height-65)/((Math.abs(b)*w+Math.abs(a)*d)*tilt+Math.max(baseHeight.value,seaLevel.value+64)))
     const h=Math.max(5,baseHeight.value*scale),water=(seaLevel.value+64)*scale
     function point(x,z,y){return [width/2+((x-.5)*w*a-(z-.5)*d*b)*scale,height/2+((x-.5)*w*b+(z-.5)*d*a)*tilt*scale+Math.max(h,water)/2-y]}
     function path(points,color,fill){
      c.beginPath();c.moveTo(...points[0])
      for(let j=1;j<points.length;j++)c.lineTo(...points[j])
      if(fill){c.closePath();c.fillStyle=fill;c.fill()}
      c.strokeStyle=color;c.stroke()
     }
     const corners=[[0,0],[1,0],[1,1],[0,1]]
     function face(level,fill,line){path(corners.map(p=>point(p[0],p[1],level)),line,fill)}
     for(let i=0;i<4;i++){
      let p=corners[i],q=corners[(i+1)%4]
      if(point(...p,0)[0]<point(...q,0)[0])continue
      path([point(...p,0),point(...q,0),point(...q,h),point(...p,h)],"#82765e",i%2?"#594c3b":"#73624a")
      if(water>h)path([point(...p,h),point(...q,h),point(...q,water),point(...p,water)],"#558caf","#365974")
     }
     face(h,"#4a8065","#98c1a1")
     if(water>h)face(water,"#427da6bb","#76cef2")
     const level=Math.max(water,h)
     for(let i=0;i<=nx.value;i++)path([point(i/nx.value,0,level),point(i/nx.value,1,level)],"#c9ece099")
     for(let j=0;j<=nz.value;j++)path([point(0,j/nz.value,level),point(1,j/nz.value,level)],"#c9ece099")
     c.font="12px sans-serif";c.textAlign="center";c.fillStyle="#d0e5ed"
     for(const label of [[.5,b>0?1:0,"X  "+w],[a>0?1:0,.5,"Z  "+d]]) {
      const pos=point(label[0],label[1],0)
      c.fillText(label[2],Math.max(30,Math.min(width-30,pos[0])),Math.min(height-4,pos[1]+18))
     }
    }
    MouseArea{
     anchors.fill:parent;property point start
     onPressed:m=>start=Qt.point(m.x,m.y)
     onPositionChanged:m=>{if(pressed){preview.angle+=(m.x-start.x)*.012;preview.tilt=Math.max(.08,Math.min(1,preview.tilt+(m.y-start.y)*.006));start=Qt.point(m.x,m.y)}}
     onWheel:w=>preview.zoom=Math.max(.5,Math.min(3,preview.zoom*(w.angleDelta.y>0?1.1:.91)))
     onDoubleClicked:{preview.zoom=1;preview.angle=.55;preview.tilt=.49}
    }
   }
   Column{anchors.bottom:parent.bottom;anchors.left:parent.left;anchors.margins:16;spacing:4
    Label{color:Theme.text;text:qsTr("地表 Y  ")+(baseHeight.value-64)+qsTr("     海面 Y  ")+seaLevel.value}
    Label{color:Theme.muted;text:qsTr("拖动旋转  ·  滚轮缩放  ·  双击复位")}
   }
  }
 }
}