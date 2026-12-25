import "Theme.js" as Theme
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

Rectangle {
 id: root
 color: Theme.panel
 objectName:"pcgGraphEditor"
 property bool rangePreset:false
 property bool terrainMode:false
 readonly property var types: {
     const catalog=terrainMode ? editor.terrainTypes() : editor.pcgNodeTypes
     return catalog.map(s=>{
         const choices={}
         for(const key in s.choices)choices[key]=s.choices[key].map(v=>qsTranslate("Node",v))
         return Object.assign({},s,{name:qsTranslate("Node",s.name),description:qsTranslate("Node",s.description||""),choices:choices})
     })
 }
 property string fieldSignature:""
 GraphMacros {id:macros;host:root;board:canvasView}
 readonly property alias macroTools:macros
 function nodeSpec(n) {
     return n?.type==="macro" && n.parameters?.definition?macros.spec(n.parameters.definition):spec(n?.type||"")
 }
 property var pendingTerrain:null
 property bool terrainScrubbing:false
 property bool unbuilt:false
 function submitTerrain(g) {
     if (editor.generatingTerrain) return false
     if(!editor.stageTerrain(graphId,g))return false
     refresh()
     message=qsTr("草稿已更新 · Ctrl+S 保存，构建后应用到场景")
     return true
 }
 signal graphImported(string assetId)
 property string graphId: ""
 property var graph: ({nodes:[],connections:[]})
 property string selected: ""

 property string message: ""
 property string signature:""
 property bool committingMove:false
 property string detailId:""
 onSelectedChanged: {
     if(canvasView.mode) detailDelay.restart()
     else detailId=selected
 }
 Timer {
     id:detailDelay
     interval:35
     onTriggered:{
         if(canvasView.mode){restart();return}
         root.detailId=root.selected
     }
 }
 function commitMove(g,ids) {
     const changes=g.nodes.filter(n=>ids.includes(n.id)).map(n=>({id:n.id,x:n.parameters.uiX,y:n.parameters.uiY}))
     if(!editor.moveGraphNodes(g.id,terrainMode,changes))return
     committingMove=true
     canvasView.delta=Qt.point(0,0)
     graph=g
     signature=JSON.stringify(g)
     committingMove=false
     message=qsTr("已调整布局 · Ctrl+Z 撤销")
 }
 property bool parameterGesture:false
 function beginParameter(){if(terrainMode){terrainScrubbing=true;return}parameterGesture=editor.beginCreationParameterEdit()}
 function finishParameter(cancel){
     if(terrainScrubbing){
         terrainScrubbing=false
         if(!cancel && pendingTerrain)submitTerrain(pendingTerrain)
         pendingTerrain=null
         return
     }if(parameterGesture){parameterGesture=false;signature="";editor.endCreationParameterEdit(cancel)}}
 onVisibleChanged:if(!visible){finishParameter(true);canvasView.cancel()}
 Component.onDestruction:finishParameter(true)
 function refresh(){if(editor.creationBusy)return;unbuilt=terrainMode && editor.terrainPending(graphId);let value=terrainMode?editor.terrainGraph(graphId):editor.graphData(graphId),sig=JSON.stringify(value);if(sig===signature)return;signature=sig;graph=value.nodes?value:{nodes:[],connections:[]}
     fieldSignature=JSON.stringify(graph,(key,v)=>key==="uiX"||key==="uiY"?undefined:v)
 }

 onGraphIdChanged: {
     finishParameter(true)
     signature = ""
     refresh()
     canvasView.resetView()
 }
 Component.onCompleted: { refresh(); canvasView.resetView() }
 Connections {target:editor;function onChanged(){root.refresh()} function onLayoutRestored(){root.refresh()}}
 function clone(){return JSON.parse(JSON.stringify(graph))}
 readonly property var catalog: {
     const entries = Object.create(null)
     for (const s of types) entries[s.type] = s
     return entries
 }
 readonly property var groups:terrainMode?["生成","塑形","侵蚀","选区","合成","输出","宏"]:["输入","空间","地形","噪声","选区","运算","输出","宏"]
 readonly property var combineModes:[qsTr("平滑取高"),qsTr("平滑取低"),qsTr("相加"),qsTr("相减"),qsTr("相乘"),qsTr("滤色"),qsTr("叠加细节"),qsTr("替换")]
 function categoryOf(t) {return t==="macro"?"宏":spec(t).category||""}
 function stepFor(key,type) {
     if(["seed","octaves","steps","iterations","depth","spacing","minScale","maxScale","embed"].includes(key))
         return {step:1000,drag:key==="seed"?1000:250,quantum:1000}
     if(["windDirection","windDrift","scale","warp","direction","distance","minSlope","maxSlope","altitude"].includes(key)
        || (key==="radius" && type==="blur"))
         return {step:1000,drag:1000,quantum:type==="blur"?1000:1}
     if(key==="talus")return {step:1,drag:1,quantum:1}
     if(!terrainMode && ["min","max","feather","inMin","inMax"].includes(key))
         return {step:1000,drag:500,quantum:1}
     return {step:10,drag:10,quantum:1}
 }
 function spec(type){return catalog[type] || {name:type,inputs:[],parameters:{}}}
 function save(g) {
     if (!graph.id || editor.commandBusy) return false
     if (terrainMode && (g.nodes.length>64 || g.connections.length>192)) {
         message=qsTr("每张地形图最多支持 64 个节点和 192 条连接")
         return false
     }
     if (g.nodes.length > 256 || g.connections.length > 1024) {
         message = qsTr("每张图最多支持 256 个节点和 1024 条连接")
         return false
     }
     if (terrainMode) return submitTerrain(g)
     const ok = editor.creationEdit("graph",g)
     message = ok ? qsTr("已更新 · Ctrl+Z 撤销") : qsTr("修改未提交，请检查错误提示")
     refresh()
     return ok
 }
 function patchParam(key,value,preview){if(detailId!==selected)return;let g=clone();for(let n of g.nodes)if(n.id===selected)n.parameters[key]=value;if(preview&&terrainMode)pendingTerrain=g;else if(preview)editor.previewCreationParameter("graph",g);else save(g)}
 function paramName(k){return ({
    colors:qsTr("配色"),colorA:qsTr("颜色 A"),colorB:qsTr("颜色 B"),component:qsTr("通道"),rgb:qsTr("RGB 颜色混合"),
    seaOffset:qsTr("海平面偏移（格）"),shelfWidth:qsTr("浅海宽度 · 图幅比"),shelfDepth:qsTr("架缘水深（格）"),slopeWidth:qsTr("大陆坡宽度 · 图幅比"),
    oceanDepth:qsTr("深海水深（格）"),landWidth:qsTr("内陆过渡 · 图幅比"),landRise:qsTr("陆地高出海面（格）"),
    field:qsTr("输出字段"),vectorMode:qsTr("位移方式"),boundary:qsTr("边界处理"),bipolar:qsTr("双向偏移"),cellSize:qsTr("晶格宽度"),grid:qsTr("格型"),variation:qsTr("高度变化"),
    gap:qsTr("格缝"),bevel:qsTr("倒角"),cut:qsTr("下切深度"),jitter:qsTr("单元抖动"),metric:qsTr("距离度量"),persistence:qsTr("振幅衰减"),lacunarity:qsTr("频率倍率"),midpoint:qsTr("中值"),
    repeat:qsTr("重复次数"),profile:qsTr("渐变剖面"),ring:qsTr("环心比"),mouth:qsTr("火山口占比"),rim:qsTr("边沿高度"),skew:qsTr("峰值位置"),rift:qsTr("双侧裂谷"),
    bias:qsTr("偏置"),gain:qsTr("增益"),interpolation:qsTr("插值方式"),axis:qsTr("翻转方式"),period:qsTr("周期"),translateX:qsTr("平移 X"),translateZ:qsTr("平移 Z"),
    zoomX:qsTr("缩放 X"),zoomZ:qsTr("缩放 Z"),elevation:qsTr("法线仰角（度）"),tolerance:qsTr("容差"),relative:qsTr("相对海面"),tilt:qsTr("地层倾斜"),
    snowLine:qsTr("雪线"),thickness:qsTr("厚度"),drift:qsTr("风力"),depositRate:qsTr("沉积比例"),transport:qsTr("搬运比例"),area:qsTr("汇水面积比"),blurMode:qsTr("平滑模式"),
    width:qsTr("海岸带宽度"),range:qsTr("保边阈值"),plateau:qsTr("平台宽度调整"),stepHeight:qsTr("级高 · 0 按级数"),radiusX:qsTr("横向半径 · 0–1"),radiusZ:qsTr("纵向半径 · 0–1"),extend:qsTr("区间外延伸"),linear:qsTr("线性过渡"),rawGradient:qsTr("原始高度差"),inset:qsTr("边界内缩比例"),mode:qsTr("合成方式"),strength:qsTr("强度"),iterations:qsTr("迭代次数 1–32"),talus:qsTr("滑坡阈值"),direction:qsTr("方向（度）"),distance:qsTr("位移距离"),seed:qsTr("随机种子"),centerX:qsTr("中心 X · 0–1"),centerZ:qsTr("中心 Z · 0–1"),warp:qsTr("扰动幅度"),steps:qsTr("阶地级数"),softness:qsTr("柔和度"),probability:qsTr("按权重渐变铺设"),altitude:qsTr("雪线高度"),windDirection:qsTr("来风角度 · 0° 西 / 90° 北"),windDrift:qsTr("迎风积雪下延（格）"),lee:qsTr("背风减雪 · 0–1"),biome:qsTr("群系染色 · 整列"),minSlope:qsTr("起始坡度"),maxSlope:qsTr("最大坡度"),a:qsTr("输入 A"),b:qsTr("输入 B"),t:qsTr("混合权重"),name:qsTr("暴露参数名"),default:qsTr("默认值"),graph:qsTr("内嵌字段子图"),value:qsTr("输入值"),threshold:qsTr("阈值"),block:qsTr("表层方块"),under:qsTr("下层方块"),depth:qsTr("材料深度（格）"),alternatives:qsTr("加权材质"),assets:qsTr("加权结构"),assetId:qsTr("散布资产"),density:qsTr("密度 0–1"),spacing:qsTr("采样格距（最小间距为一半）"),rotation:qsTr("随机朝向"),minScale:qsTr("最小整数缩放"),maxScale:qsTr("最大整数缩放"),embed:qsTr("根部埋入深度"),scale:qsTr("噪声尺度（格）"),octaves:qsTr("噪声层数"),amplitude:qsTr("幅度"),offset:qsTr("偏移"),min:qsTr("下限"),max:qsTr("上限"),feather:qsTr("过渡宽度"),inMin:qsTr("输入下限"),inMax:qsTr("输入上限"),outMin:qsTr("输出下限"),outMax:qsTr("输出上限"),exponent:qsTr("曲线指数"),radius:qsTr("半径"),points:qsTr("蒙版点 [[x,z]]")})[k]||k}
 function node(id){for(let n of graph.nodes||[])if(n.id===id)return n;return null}
 ColumnLayout {
  anchors.fill:parent;spacing:0
  RowLayout {
   Layout.fillWidth:true;Layout.margins:8
   WorkbenchButton {text:qsTr("＋ 添加节点"); enabled:!!root.graph.id; onClicked:canvasView.showMenu(Qt.point(24,12))}
   Repeater {
       model:root.width>(root.terrainMode?655:820)?root.groups:[]
       delegate:WorkbenchButton {
           id:categoryButton
           required property string modelData
           objectName:"nodeCategory_"+modelData
           readonly property bool full:root.width>(root.terrainMode?945:1110)+(editor.language==="zh-CN"?0:260)
           implicitWidth:full?Math.max(62,contentItem.implicitWidth+9):28
           flat:true;padding:3
           ToolTip.visible:hovered;ToolTip.text:qsTranslate("Category",modelData);ToolTip.delay:350;Accessible.name:ToolTip.text
           contentItem:RowLayout {
               spacing:3
               WorkbenchGlyph {kind:categoryButton.modelData;ink:canvasView.groupColor(kind);Layout.alignment:Qt.AlignHCenter}
               Label {visible:categoryButton.full;text:qsTranslate("Category",categoryButton.modelData);color:Theme.text}
           }
           onClicked:canvasView.showMenu(Qt.point(x,12),null,null,false,modelData)
       }
   }
   WorkbenchButton {text:qsTr("聚焦所选");visible:!root.terrainMode; enabled:canvasView.picked.length>0; onClicked:canvasView.frame(true)}
   WorkbenchButton {text:qsTr("显示全部"); onClicked:canvasView.frame(false)}
   WorkbenchCheckBox {visible:root.width>(root.terrainMode?850:1020);text:qsTr("网格吸附"); checked:true; onToggled:canvasView.snapping=checked}
   WorkbenchButton {text:qsTr("拆分旧混合图");visible:root.graph.version===1 && (root.graph.nodes||[]).some(n=>n.type==="output_surface") && (root.graph.nodes||[]).some(n=>n.type==="output_scatter");onClicked:editor.splitMixedGraph(root.graphId)}
   Item {Layout.fillWidth:true}
   WorkbenchButton {visible:root.terrainMode&&editor.generatingTerrain;text:qsTr("生成中 · 取消");onClicked:editor.cancelTerrainGeneration()}
   WorkbenchButton {visible:root.terrainMode;enabled:!root.unbuilt&&!editor.generatingTerrain;text:qsTr("导出 16 位 PNG");onClicked:heightFile.open()}
   WorkbenchButton {text:qsTr("导入图…");visible:!root.terrainMode;onClicked:{graphFile.fileMode=FileDialog.OpenFile;graphFile.currentFolder=editor.dialogFolder("pcgGraphImport");graphFile.open()}}
   WorkbenchButton {text:qsTr("保存图…");visible:!root.rangePreset&&!root.terrainMode;enabled:!!root.graph.id;onClicked:{graphFile.fileMode=FileDialog.SaveFile;graphFile.currentFolder=editor.dialogFolder("pcgGraphSave");graphFile.open()}}
  }
  SplitView {
   Layout.fillWidth:true;Layout.fillHeight:true
   PcgCanvas {
       id: canvasView
       host: root
       SplitView.fillWidth: true
       SplitView.minimumWidth: 260
       enabled: !!root.graph.id && !editor.creationBusy && !(root.terrainMode && editor.generatingTerrain)
   }
   WorkbenchScrollView {
    id:nodeDetailsScroll;enabled:!root.terrainMode||!editor.generatingTerrain
    background: Rectangle {color:Theme.panel}
    SplitView.preferredWidth:285;SplitView.minimumWidth:240;clip:true;contentWidth:availableWidth
    ColumnLayout {
     width:nodeDetailsScroll.availableWidth;spacing:8
     property var current:root.node(root.detailId)
     PanelHeading {
      Layout.leftMargin:12;Layout.rightMargin:8
      title:parent.current?root.nodeSpec(parent.current).name:qsTr("节点详情")
      glyph:root.terrainMode?"terrain":"graph"
      nodeType:parent.current?.type||""
      nodeColor:canvasView.tone(nodeType)
      helpName:"nodeDetailsHelp"
      hint:{
       if(!parent.current)return qsTr("右键添加或拖动平移，滚轮缩放，左键框选。F 聚焦，Ctrl+D 创建副本，Delete 删除。\n")+
           qsTr("从输出拖出新线，保留原有连线。拖动已连接的输入可改接线尾，拖到空白处断开。拖到节点自动吸附，移到指定行可选端口。右键单击连线或 Alt 单击端口断开。Shift 拖到空白处添加节点。")+
           (root.terrainMode?"\n"+qsTr("从生成节点开始，接到高度输出。用实例蒙版控制与其他地形的交界。"):"")
       const lines=[root.nodeSpec(parent.current).description||""]
       lines.push(isolatePad.enabled?qsTr("点击或拖动预览图定位中心。横纵半径控制保留范围，羽化控制交界。"):curve.visible?qsTr("在预览图拖动控制点，左键追加，右键移除。半径使用 0 至 1 的相对值。"):root.terrainMode?qsTr("黑色为 0，白色为 1。将字段接到对应输出，构建后可在材质和散点图直接读取。"):qsTr("字段预览中黑色为 0，白色为 1。手绘蒙版可点击图像绘制圆盘，范围取当前图的第一个实例。"))
       if(numericFields.count>0)lines.push(qsTr("拖动数值时，Shift 精调 ×0.1，Ctrl 快调 ×10。"))
       return lines.filter(Boolean).join("\n")
      }
     }
     RowLayout {
      visible:root.node(root.detailId)?.type==="macro";Layout.leftMargin:12;Layout.rightMargin:12;Layout.fillWidth:true
      WorkbenchButton {objectName:"unpackMacro";text:qsTr("展开编辑");Layout.fillWidth:true;onClicked:macros.unpack(root.detailId)}
      WorkbenchButton {objectName:"storeMacro";text:qsTr("另存到宏库");Layout.fillWidth:true;onClicked:macros.storeCopy(root.node(root.detailId))}
      WorkbenchButton {
       objectName:"exportMacro";implicitWidth:32;ToolTip.visible:hovered;ToolTip.text:qsTr("导出宏及当前参数");Accessible.name:ToolTip.text
       contentItem:Item {WorkbenchGlyph{kind:"输出";anchors.centerIn:parent}}
       onClicked:macros.exportNode(root.detailId)
      }
     }
     Image {
      id:fieldPreview;visible:!!root.detailId; Layout.fillWidth:true;Layout.preferredHeight:180;fillMode:Image.PreserveAspectFit;cache:false
      property string activeNode: root.detailId
      property int ticket:-1
      onActiveNodeChanged: {ticket=-1; source=""; previewDelay.restart() }
      Connections { target:editor; function onFieldReady(number,url){if(number===fieldPreview.ticket)fieldPreview.source=url} }
      Connections { target:root; function onFieldSignatureChanged(){fieldPreview.ticket=-1;previewDelay.restart()} }
      Timer {
          id: previewDelay
          interval: 100
          onTriggered: {
              if (canvasView.mode) {restart();return}
              fieldPreview.ticket = root.visible && root.node(root.detailId) ? editor.requestField(root.graphId,root.detailId,root.terrainMode) : -1
          }
      }

      TerrainHandlePad {
       id:pad
       host:root
       anchors.centerIn:parent
       width:Math.min(parent.width,parent.height);height:width
      }
      Canvas {
       id:curve
       anchors.centerIn:parent
       width:Math.min(parent.width,parent.height);height:width
       property var pathNode:root.node(root.detailId)
       visible:root.terrainMode && !!pathNode && pathNode.type==="spline"
       property var knots:visible?(pathNode.parameters.points||root.spec(pathNode.type).parameters.points):[]
       property var activeKnots:knots
       onKnotsChanged:{activeKnots=knots;requestPaint()}
       onActiveKnotsChanged:requestPaint()
       onPaint:{
        const ctx=getContext("2d")
        ctx.reset()
        if(!visible||activeKnots.length<2)return
        ctx.lineWidth=1.5;ctx.strokeStyle="#4fcaff";ctx.beginPath()
        ctx.moveTo(activeKnots[0][0]*width,activeKnots[0][1]*height)
        for(let p of activeKnots)ctx.lineTo(p[0]*width,p[1]*height)
        ctx.stroke()
        for(let p of activeKnots){
         ctx.beginPath();ctx.arc(p[0]*width,p[1]*height,4,0,2*Math.PI)
         ctx.fillStyle="#ffffff";ctx.fill();ctx.stroke()
        }
       }
       MouseArea {
        anchors.fill:parent;acceptedButtons:Qt.LeftButton|Qt.RightButton;preventStealing:true
        property int handle:-1
        function coord(m){return [Math.max(0,Math.min(1,m.x/width)),Math.max(0,Math.min(1,m.y/height))]}
        onPressed:function(m){
         const a=curve.knots.slice(),p=coord(m)
         handle=a.findIndex(q=>Math.hypot(p[0]-q[0],p[1]-q[1])*width<10)
         if(m.button===Qt.RightButton){
          if(handle>=0&&a.length>2){a.splice(handle,1);root.patchParam("points",a)}
          handle=-1;return
         }
         if(handle<0&&a.length<64){handle=a.length;a.push(p)}
         if(handle>=0){curve.activeKnots=a;root.beginParameter();root.patchParam("points",a,true)}
        }
        onPositionChanged:function(m){
         if(handle<0)return
         const a=curve.activeKnots.slice();a[handle]=coord(m)
         curve.activeKnots=a;root.patchParam("points",a,true)
        }
        onReleased:{if(handle>=0)root.finishParameter(false);handle=-1}
        onCanceled:{curve.activeKnots=curve.knots;root.finishParameter(true);handle=-1}
       }
      }
      MouseArea {
       id:isolatePad;objectName:"isolatePad"
       anchors.centerIn:parent;width:Math.min(parent.width,parent.height);height:width
       readonly property var selected:root.node(root.detailId)
       readonly property var maskKeys:{
        if(selected?.type!=="macro")return null
        const d=selected.parameters.definition
        const masks=d.nodes.filter(n=>n.type==="isolate")
        if(masks.length!==1)return null
        const mapping={}
        for(const field of d.fields)if(field.node===masks[0].id)mapping[field.param]=field.key
        if(mapping.centerX && mapping.centerZ)return mapping
        return null
       }
       enabled:root.terrainMode && (selected?.type==="isolate" || !!maskKeys)
       visible:enabled;preventStealing:true;cursorShape:Qt.CrossCursor
       function shiftCenter(m){
        const g=root.clone(),p=g.nodes.find(n=>n.id===root.detailId).parameters
        p[maskKeys?.centerX||"centerX"]=Math.max(0,Math.min(1,m.x/width))
        p[maskKeys?.centerZ||"centerZ"]=Math.max(0,Math.min(1,m.y/height))
        root.pendingTerrain=g
       }
       onPressed:function(m){root.beginParameter();shiftCenter(m)}
       onPositionChanged:function(m){if(pressed)shiftCenter(m)}
       onReleased:root.finishParameter(false)
       onCanceled:root.finishParameter(true)
       readonly property var params:{
        if(!enabled)return {}
        const p=(root.pendingTerrain||root.graph).nodes.find(n=>n.id===root.detailId)?.parameters||{}
        if(!maskKeys)return p
        const values=Object.assign({},p.definition?.nodes.find(n=>n.type==="isolate")?.parameters||{})
        for(const k of Object.keys(maskKeys))values[k]=p[maskKeys[k]]
        return values
       }
       clip:true
       Canvas {
        anchors.fill:parent
        property var dataSet:isolatePad.params
        onDataSetChanged:requestPaint()
        onVisibleChanged:if(visible)requestPaint()
        onPaint:{
         const c=getContext("2d"),p=dataSet
         c.reset()
         c.strokeStyle="#8ed5ff"
         c.lineWidth=1.5
         const x=(p.centerX??.5)*width,y=(p.centerZ??.5)*height
         for(let ratio of [1,1-Math.max(0,Math.min(1,p.feather??.2))]){
          if(ratio<=0)continue
          const rx=Math.max(.0001,p.radiusX??.34)*width*ratio,rz=Math.max(.0001,p.radiusZ??.34)*height*ratio
          c.globalAlpha=ratio===1?1:.55
          c.beginPath();c.ellipse(x-rx,y-rz,2*rx,2*rz);c.stroke()
         }
        }
       }
       Rectangle {
        readonly property var params:isolatePad.params
        x:(params.centerX??.5)*parent.width-5;y:(params.centerZ??.5)*parent.height-5
        width:10;height:10;radius:5;border.color:"white";color:Theme.accent
       }
      }
      MouseArea {anchors.fill:parent;enabled:!!root.node(root.detailId)&&root.node(root.detailId).type==="paint_mask"
       function paint(m){let vols=editor.pcgVolumes.filter(v=>v.graphId===root.graph.id),v=vols.length?vols[0]:{footprint:[-32,-32,64,64]};let size=Math.min(width,height),left=(width-size)/2,top=(height-size)/2;if(m.x<left||m.x>left+size||m.y<top||m.y>top+size)return;let pts=(root.node(root.detailId).parameters.points||[]).slice();pts.push([v.footprint[0]+(m.x-left)/size*v.footprint[2],v.footprint[1]+(m.y-top)/size*v.footprint[3]]);root.patchParam("points",pts)}
       onClicked:function(m){paint(m)}
      }
     }
     ColumnLayout {
      Layout.fillWidth:true;Layout.leftMargin:12;Layout.rightMargin:12
      visible:pad.visible
      Label {
       Layout.fillWidth:true;wrapMode:Text.WordWrap;color:Theme.secondary
       text:pad.shapes?qsTr("拖动白点 · 单击加点 · 右键删点\nShift 拖动或按住中键移动同组形状"):pad.remap?qsTr("拖动调节 · 单击加点 · 右键删点"):qsTr("拖动两端调整方向和范围")
      }
      WorkbenchComboBox {
       visible:pad.remap;Layout.fillWidth:true
       model:[qsTr("曲线预设…"),qsTr("线性"),qsTr("S 形"),qsTr("提亮阴影"),qsTr("反向")]
       onActivated:{
        const a=[[],[[0,0],[1,1]],[[0,0],[.3,.12],[.7,.88],[1,1]],[[0,0],[.3,.56],[1,1]],[[0,1],[1,0]]]
        if(currentIndex>0)root.patchParam("points",a[currentIndex])
        currentIndex=0
       }
      }
      ColumnLayout {
       visible:pad.shapes;Layout.fillWidth:true
       WorkbenchComboBox {
        Layout.fillWidth:true;objectName:"activeShape"
        model:pad.list.map((s,i)=>(i+1)+" · "+pad.names[s.kind??0]+(s.group?qsTr(" · 组 ")+s.group:""))
        currentIndex:pad.current
        onActivated:pad.selected=currentIndex
       }
       RowLayout {
        Layout.fillWidth:true
        WorkbenchComboBox {id:newShape;model:pad.names;Layout.fillWidth:true}
        WorkbenchButton {objectName:"addShape";text:qsTr("添加");implicitWidth:54;onClicked:pad.add(newShape.currentIndex)}
       }
       RowLayout {
        Layout.fillWidth:true
        WorkbenchButton {text:qsTr("复制");Layout.fillWidth:true;onClicked:pad.duplicate()}
        WorkbenchButton {text:qsTr("删除");enabled:pad.list.length>1;Layout.fillWidth:true;onClicked:pad.remove()}
       }
       RowLayout {
        Repeater {
         model:["↶ 15°","↷ 15°","−10%","+10%"]
         WorkbenchButton {
          required property string modelData;required property int index
          text:modelData;implicitWidth:42;Layout.fillWidth:true
          objectName:"shapeTransform"+index
          onClicked:pad.adjust([1,1,.9,1.1][index],[-15,15,0,0][index])
         }
        }
       }
       WorkbenchComboBox {
        Layout.fillWidth:true;model:[qsTr("合并"),qsTr("挖除"),qsTr("相交"),qsTr("覆盖"),qsTr("相加"),qsTr("相减")]
        currentIndex:pad.figure.operation||0
        onActivated:pad.set("operation",currentIndex)
       }
       Repeater {
        model:[["group",qsTr("分组 · 0 独立"),0],["height",qsTr("高度"),1],["opacity",qsTr("不透明度"),1],
               ["inside",qsTr("内羽化"),.02],["outside",qsTr("外羽化"),.02],["rough",qsTr("扰动"),0],["width",qsTr("路径半宽"),.04]]
        RowLayout {
         id:shapeRow
         required property var modelData
         visible:modelData[0]!=="width" || pad.figure.kind===2
         Layout.fillWidth:true
         Label {text:shapeRow.modelData[1];color:Theme.secondary;Layout.fillWidth:true}
         WorkbenchSpinBox {
          objectName:"shape_"+shapeRow.modelData[0]
          readonly property int factor:shapeRow.modelData[0]==="group"?1:1000
          from:0;to:factor===1?32:1000;stepSize:factor===1?1:5
          Layout.preferredWidth:99
          value:Math.round((pad.figure[shapeRow.modelData[0]]??shapeRow.modelData[2])*factor)
          textFromValue:v=>String(v/factor)
          valueFromText:t=>Math.round(Number(t)*factor)
          onValueModified:if(!scrubbing)pad.set(shapeRow.modelData[0],value/factor)
          onScrubFinished:cancelled=>{if(!cancelled)pad.set(shapeRow.modelData[0],value/factor)}
         }
        }
       }
      }
     }
     Loader {
      Layout.fillWidth:true;Layout.leftMargin:12;Layout.rightMargin:12
      active:root.node(root.detailId)?.type==="subgraph";visible:active
      sourceComponent:Component {
       ReferencePicker {
        objectName:"pcgSubgraph";kind:"graph";excludeId:root.graphId
        selected:root.node(root.detailId)?.parameters.graph?.id||""
        label:root.node(root.detailId)?.parameters.graph?.name||""
        allowClear:true
        onChosen:id=>{
            if(!id){root.patchParam("graph",{});return}
            const result=editor.fieldGraph(id)
            if(result.error){root.message=result.error;return}
            root.patchParam("graph",result.graph)
            root.message=qsTr("已复制该图的数值分支。地表和散布设置保留在原图。")
        }
       }
      }
     }
     WorkbenchButton {
      Layout.fillWidth:true;Layout.leftMargin:12;Layout.rightMargin:12
      visible:root.terrainMode && root.node(root.detailId)?.type==="image_input"
      text:root.node(root.detailId)?.parameters.bitmap?qsTr("重新定位 PNG…"):qsTr("选择 PNG…")
      objectName:"terrainSelectImage";onClicked:{imageFile.embed=false;imageFile.open()}
     }
     WorkbenchButton {
      Layout.fillWidth:true;Layout.leftMargin:12;Layout.rightMargin:12
      visible:root.terrainMode && root.node(root.detailId)?.type==="image_input"
      text:(root.node(root.detailId)?.parameters.bitmap||"").startsWith("png:")?qsTr("替换已嵌入的 PNG…"):qsTr("嵌入 PNG（≤ 512 KiB）…")
      onClicked:{imageFile.embed=true;imageFile.open()}
     }
     RowLayout {
      visible:root.terrainMode && !!root.detailId
      Layout.fillWidth:true;Layout.leftMargin:12;Layout.rightMargin:12
      WorkbenchComboBox {
       id:bitmapMode;Layout.fillWidth:true;model:[qsTr("节点位图"),qsTr("数值蒙版 · 16 位"),qsTr("湿度 / 侵蚀 / 沉积 RGB")]
      }
      WorkbenchButton {
       objectName:"exportTerrainField";text:qsTr("导出…");implicitWidth:66
       enabled:bitmapMode.currentIndex!==2||!root.unbuilt
       onClicked:bitmapFile.open()
      }
     }
     Repeater {
      id:numericFields
      // Keep editors alive when the values or node positions change.
      property string keys:{
       const n=root.node(root.detailId)
       if(!n)return ""
       return Object.keys(Object.assign({},root.nodeSpec(n).parameters,n.parameters))
           .filter(k=>!["uiX","uiY","graph","points","shapes","bitmap","definition"].includes(k)).join("|")
      }
      model:keys?keys.split("|"):[]
      delegate:ColumnLayout {
       id:row
       required property string modelData
       Layout.fillWidth:true;Layout.leftMargin:12;Layout.rightMargin:12
       readonly property var current:root.node(root.detailId)
       readonly property string kind:current?.type||""
       readonly property var fieldValue:current?(current.parameters[modelData]??root.nodeSpec(current).parameters[modelData]):undefined
       readonly property bool blendMode:kind==="combine" && modelData==="mode"
       readonly property var choices:root.spec(kind).choices?.[modelData]||
           ({vectorMode:[qsTr("兼容引导图"),qsTr("角度与强度"),qsTr("X / Z 双轴")],boundary:[qsTr("钳制"),qsTr("镜像"),qsTr("循环")],
             blurMode:[qsTr("十字平滑"),qsTr("方向性"),qsTr("保边")],field:kind==="erode"?[qsTr("冲刷后高度"),qsTr("流量"),qsTr("侵蚀量"),qsTr("沉积量")]:null})[modelData]
       readonly property bool option:["extend","linear","rawGradient","bipolar","relative","rift","rgb"].includes(modelData)
       readonly property bool material:modelData==="block"||modelData==="under"
       readonly property bool weighted:modelData==="assets"||modelData==="alternatives"
       readonly property var exported:kind==="macro"?macros.display(current.parameters.definition).fields.find(f=>f.key===modelData):null
       readonly property var sensitivity:macros.sensitivity(current,modelData)
       visible:fieldValue!==undefined && !(kind==="combine" && modelData==="softness" && (current?.parameters.mode||0)>1)
       Label {text:row.exported?.label||root.paramName(row.modelData);Layout.fillWidth:true;elide:Text.ElideRight;color:Theme.secondary}
       Loader {
        Layout.fillWidth:true
        sourceComponent:(row.modelData==="colorA"||row.modelData==="colorB")?colorField:row.modelData==="biome"?biomeField:row.weighted?weightsField:row.material||row.modelData==="assetId"?referenceField:row.blendMode?modeField:row.choices?choiceField:row.option?toggleField:typeof row.fieldValue==="number"?numberField:
                        typeof row.fieldValue==="boolean"?toggleField:textField
       }
       Component {
        id:colorField
        RowLayout {
         Rectangle {
          implicitWidth:24;implicitHeight:24;radius:3
          color:"#"+(Number(row.fieldValue)||0).toString(16).padStart(6,"0")
         }
         WorkbenchTextField {
          Layout.fillWidth:true;maximumLength:7
          text:"#"+(Number(row.fieldValue)||0).toString(16).padStart(6,"0").toUpperCase()
          onEditingFinished:{
           if(/^#?[a-f0-9]{6}$/i.test(text))root.patchParam(row.modelData,parseInt(text.replace("#",""),16))
           else root.message=qsTr("请填写六位十六进制色值")
          }
         }
        }
       }
       Component {
        id:biomeField
        WorkbenchComboBox {
         objectName:"pcgBiome";model:[qsTr("保持原群系"),qsTr("森林"),qsTr("针叶林"),qsTr("桦木森林"),qsTr("草甸"),qsTr("沼泽")]
         currentIndex:Number(row.fieldValue)
         onActivated:root.patchParam("biome",currentIndex)
        }
       }
       Component {
        id:choiceField
        WorkbenchComboBox {
         objectName:"terrainChoice_"+row.modelData
         model:row.choices||[];currentIndex:Number(row.fieldValue)
         onActivated:root.patchParam(row.modelData,currentIndex)
        }
       }
       Component {
        id:modeField
        WorkbenchComboBox {
         objectName:"pcgCombineMode";model:root.combineModes;currentIndex:Number(row.fieldValue)
         onActivated:root.patchParam("mode",currentIndex)
        }
       }
       Component {
        id:textField
        WorkbenchTextField {
         text:typeof row.fieldValue==="object"?JSON.stringify(row.fieldValue):String(row.fieldValue??"")
         onEditingFinished:{
          if(!row.current || row.fieldValue===undefined)return
          try {
           const value=typeof row.fieldValue==="object"?JSON.parse(text):text
           if(text!==(typeof row.fieldValue==="object"?JSON.stringify(row.fieldValue):String(row.fieldValue)))
               root.patchParam(row.modelData,value)
          } catch(e){root.message=qsTr("参数格式错误：")+e}
         }
        }
       }
       Component {
        id:numberField
        WorkbenchSpinBox {
         from:-100000000;to:100000000;readonly property real multiplier:1000
         value:Math.round(Number(row.fieldValue??0)*multiplier)
         textFromValue:function(v){return String(v/multiplier)}
         valueFromText:function(t){return isFinite(Number(t))?Math.round(Number(t)*multiplier):value}
         stepSize:row.sensitivity.step;dragStep:row.sensitivity.drag
         dragQuantum:row.sensitivity.quantum;variableDrag:true
         objectName:"pcgParameter_"+row.modelData
         onScrubStarted:root.beginParameter()
         onScrubFinished:function(cancelled){root.finishParameter(cancelled)}
         onValueModified:root.patchParam(row.modelData,value/multiplier,scrubbing)
        }
       }
       Component {
        id:toggleField
        WorkbenchCheckBox {checked:!!row.fieldValue;text:qsTr("启用");onToggled:root.patchParam(row.modelData,row.option?Number(checked):checked)}
       }
       Component {
        id:referenceField
        ReferencePicker {
         objectName:"pcgRef_"+row.modelData
         selected:row.fieldValue||"";kind:row.material?"block":"structure"
         allowClear:!row.material
         onChosen:value=>root.patchParam(row.modelData,value)
        }
       }
       Component {
        id:weightsField
        ColumnLayout {
         id:weights
         readonly property bool blocks:row.modelData==="alternatives"
         readonly property string key:blocks?"block":"id"
         function change(i,field,value){
          const entries=JSON.parse(JSON.stringify(row.fieldValue||[]))
          if(i===entries.length)entries.push({weight:1})
          if(field)entries[i][field]=value
          else entries.splice(i,1)
          root.patchParam(row.modelData,entries)
         }
         Repeater {
          model:row.fieldValue||[]
          delegate:ColumnLayout {
           id:entry
           required property int index
           required property var modelData
           Layout.fillWidth:true
           ReferencePicker {
            Layout.fillWidth:true;kind:weights.blocks?"block":"structure";selected:entry.modelData[weights.key]||""
            onChosen:value=>weights.change(entry.index,weights.key,value)
           }
           RowLayout {
            Label {text:qsTr("权重");color:Theme.secondary}
            WorkbenchTextField {
             Layout.fillWidth:true;text:String(entry.modelData.weight??1)
             validator:DoubleValidator{bottom:0;locale:"C"}
             onEditingFinished:{
              if(isFinite(Number(text)) && Number(text)>0 && Number(text)!==entry.modelData.weight)
               weights.change(entry.index,"weight",Number(text))
              else text=String(entry.modelData.weight??1)
             }
            }
            WorkbenchButton {text:qsTr("移除");onClicked:weights.change(entry.index,"",0)}
           }
          }
         }
         ReferencePicker {
          objectName:"pcgAddWeighted_"+row.modelData
          Layout.fillWidth:true;kind:weights.blocks?"block":"structure";label:weights.blocks?qsTr("添加材质"):qsTr("添加结构")
          onChosen:value=>weights.change(row.fieldValue.length,weights.key,value)
         }
        }
       }
      }
     }
     Label {visible:!root.terrainMode&&!root.detailId;text:visible?qsTr("数量：")+editor.creationState.scatterCount+qsTr(" 个散布实例\n生成：")+editor.creationState.generatedCells+qsTr(" 个方块"):"";Layout.margins:12;color:Theme.secondary}
    }
   }
  }
  Label {
   Layout.fillWidth:true
   Layout.margins:8
   color:Theme.secondary
   elide:Text.ElideRight
   text:{
       if(!canvasView.sourcePin)return canvasView.hoveredWire>=0?qsTr("右键单击断开这条连线"):root.message||""
       if(canvasView.snapped){
           const input=canvasView.sourcePin.output?canvasView.over:canvasView.sourcePin
           if(canvasView.reroute && canvasView.reroute.toNode===input.id && canvasView.reroute.toPort===input.port)
               return qsTr("松开保留原连接")
           return canvasView.occupied[input.key]?qsTr("松开连接 · 已占用的输入将被替换"):qsTr("松开连接 · 移到目标行可指定端口")
       }
       if(canvasView.hoverId)return qsTr("没有兼容端口或会形成循环")
       if(canvasView.disconnectOnDrop)return qsTr("拖到其他输入改接 · 松到空白处断开这条线 · Esc 取消")
       return qsTr("松到空白处搜索兼容节点 · Esc 取消")
   }
  }
 }
 FileDialog {
    id:imageFile;property bool embed:false;nameFilters:["PNG (*.png)"]
    onAccepted:editor.chooseTerrainBitmap(root.graphId,root.detailId,selectedFile,embed)
 }
 FileDialog {
    id:bitmapFile;fileMode:FileDialog.SaveFile;defaultSuffix:"png";nameFilters:["PNG (*.png)"]
    onAccepted:editor.exportTerrainBitmap(root.graphId,root.detailId,selectedFile,bitmapMode.currentIndex)
 }
 FileDialog{id:heightFile;fileMode:FileDialog.SaveFile;defaultSuffix:"png";nameFilters:["PNG (*.png)"];onAccepted:editor.exportTerrainImage(root.graphId,selectedFile)}
 FileDialog{id:graphFile;title:fileMode===FileDialog.SaveFile?qsTr("保存 PCG 图"):qsTr("导入 PCG 图");nameFilters:["Worldbench PCG (*.wbpcg *.json)"];onRejected:editor.rememberDialogFolder(fileMode===FileDialog.SaveFile?"pcgGraphSave":"pcgGraphImport",currentFolder,true);onAccepted:{editor.rememberDialogFolder(fileMode===FileDialog.SaveFile?"pcgGraphSave":"pcgGraphImport",selectedFile);if(fileMode===FileDialog.OpenFile){let id=editor.importLibraryGraph(selectedFile);if(id)root.graphImported(id)}else editor.creationFile("save_graph",root.graphId,selectedFile)}}
}

