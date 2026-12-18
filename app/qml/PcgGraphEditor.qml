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
 readonly property var types: terrainMode ? editor.terrainTypes() : editor.pcgNodeTypes
 property string fieldSignature:""
 property var pendingTerrain:null
 property bool terrainScrubbing:false
 property bool unbuilt:false
 function submitTerrain(g) {
     if (editor.generatingTerrain) return false
     if(!editor.stageTerrain(graphId,g))return false
     refresh()
     message="草稿已更新 · Ctrl+S 保存，构建后应用到场景"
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
     message="已调整布局 · Ctrl+Z 撤销"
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
 readonly property var terrainGroups:["生成","塑形","侵蚀","选区","合成","输出"]
 readonly property var combineModes:["平滑取高","平滑取低","相加","相减","相乘","滤色","叠加细节","替换"]
 function categoryOf(t) {return spec(t).category||""}
 function stepFor(key,type) {
     if(["seed","octaves","steps","iterations","depth","spacing","minScale","maxScale","embed"].includes(key))
         return {step:1000,drag:key==="seed"?1000:250,quantum:1000}
     if(["scale","warp","direction","distance","minSlope","maxSlope","altitude"].includes(key)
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
         message="每张地形图最多支持 64 个节点和 192 条连接"
         return false
     }
     if (g.nodes.length > 256 || g.connections.length > 1024) {
         message = "每张图最多支持 256 个节点和 1024 条连接"
         return false
     }
     if (terrainMode) return submitTerrain(g)
     const ok = editor.creationEdit("graph",g)
     message = ok ? "已更新 · Ctrl+Z 撤销" : "修改未提交，请检查错误提示"
     refresh()
     return ok
 }
 function patchParam(key,value,preview){if(detailId!==selected)return;let g=clone();for(let n of g.nodes)if(n.id===selected)n.parameters[key]=value;if(preview&&terrainMode)pendingTerrain=g;else if(preview)editor.previewCreationParameter("graph",g);else save(g)}
 function paramName(k){return ({extend:"区间外延伸",linear:"线性过渡",rawGradient:"原始高度差",inset:"边界内缩比例",mode:"合成方式",strength:"强度",iterations:"迭代次数 1–32",talus:"滑坡阈值",direction:"方向（度）",distance:"位移距离",seed:"随机种子",centerX:"中心 X · 0–1",centerZ:"中心 Z · 0–1",warp:"扰动幅度",steps:"阶地级数",softness:"柔和度",probability:"按权重渐变铺设",altitude:"雪线高度",minSlope:"起始坡度",maxSlope:"最大坡度",a:"输入 A",b:"输入 B",t:"混合权重",name:"暴露参数名",default:"默认值",graph:"内嵌字段子图",value:"输入值",threshold:"阈值",block:"表层方块",under:"下层方块",depth:"材料深度（格）",alternatives:"加权材料 [{block,weight}]",assets:"加权资产 [{id,weight}]",assetId:"散布资产",density:"密度 0–1",spacing:"采样格距（最小间距为一半）",rotation:"随机朝向",minScale:"最小整数缩放",maxScale:"最大整数缩放",embed:"根部埋入深度",scale:"噪声尺度（格）",octaves:"噪声层数",amplitude:"幅度",offset:"偏移",min:"下限",max:"上限",feather:"过渡宽度",inMin:"输入下限",inMax:"输入上限",outMin:"输出下限",outMax:"输出上限",exponent:"曲线指数",radius:"半径",points:"蒙版点 [[x,z]]"})[k]||k}
 function node(id){for(let n of graph.nodes||[])if(n.id===id)return n;return null}
 ColumnLayout {
  anchors.fill:parent;spacing:0
  RowLayout {
   Layout.fillWidth:true;Layout.margins:8
   WorkbenchButton {text:"＋ 添加节点"; enabled:!!root.graph.id; onClicked:canvasView.showMenu(Qt.point(24,12))}
   Repeater {
       model:root.terrainMode && root.width>875?root.terrainGroups:[]
       delegate:WorkbenchButton {required property string modelData;text:modelData;onClicked:canvasView.showMenu(Qt.point(x,12),null,null,false,modelData)}
   }
   WorkbenchButton {text:"聚焦所选";visible:!root.terrainMode; enabled:canvasView.picked.length>0; onClicked:canvasView.frame(true)}
   WorkbenchButton {text:"显示全部"; onClicked:canvasView.frame(false)}
   WorkbenchCheckBox {visible:root.width>610;text:"网格吸附"; checked:true; onToggled:canvasView.snapping=checked}
   WorkbenchButton {text:"拆分旧混合图";visible:root.graph.version===1 && (root.graph.nodes||[]).some(n=>n.type==="output_surface") && (root.graph.nodes||[]).some(n=>n.type==="output_scatter");onClicked:editor.splitMixedGraph(root.graphId)}
   Item {Layout.fillWidth:true}
   WorkbenchButton {visible:root.terrainMode&&editor.generatingTerrain;text:"生成中 · 取消";onClicked:editor.cancelTerrainGeneration()}
   WorkbenchButton {visible:root.terrainMode;enabled:!root.unbuilt&&!editor.generatingTerrain;text:"导出 16 位 PNG";onClicked:heightFile.open()}
   WorkbenchButton {text:"导入图…";visible:!root.terrainMode;onClicked:{graphFile.fileMode=FileDialog.OpenFile;graphFile.currentFolder=editor.dialogFolder("pcgGraphImport");graphFile.open()}}
   WorkbenchButton {text:"保存图…";visible:!root.rangePreset&&!root.terrainMode;enabled:!!root.graph.id;onClicked:{graphFile.fileMode=FileDialog.SaveFile;graphFile.currentFolder=editor.dialogFolder("pcgGraphSave");graphFile.open()}}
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
     Label {text:parent.current?root.spec(parent.current.type).name:"节点详情";font.bold:true;Layout.margins:12;font.pixelSize:14}
     Label {
      Layout.fillWidth:true;Layout.leftMargin:12;Layout.rightMargin:12
      visible:root.terrainMode && !!parent.current
      text:parent.current?(root.spec(parent.current.type).description||""):""
      wrapMode:Text.Wrap;color:Theme.secondary
     }
     Label {visible:!parent.current; text:root.terrainMode?"从生成节点开始，接到高度输出。用实例蒙版控制与其他地形的交界。右键添加节点，也可以从端口拖到空白处。":"拖动端口连线，松到空白处添加节点。Alt 单击断线，Ctrl 拖动已连接的输入可改接。";wrapMode:Text.WordWrap;Layout.fillWidth:true;Layout.margins:12;color:Theme.muted}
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
      MouseArea {anchors.fill:parent;enabled:!!root.node(root.detailId)&&root.node(root.detailId).type==="paint_mask"
       function paint(m){let vols=editor.pcgVolumes.filter(v=>v.graphId===root.graph.id),v=vols.length?vols[0]:{footprint:[-32,-32,64,64]};let size=Math.min(width,height),left=(width-size)/2,top=(height-size)/2;if(m.x<left||m.x>left+size||m.y<top||m.y>top+size)return;let pts=(root.node(root.detailId).parameters.points||[]).slice();pts.push([v.footprint[0]+(m.x-left)/size*v.footprint[2],v.footprint[1]+(m.y-top)/size*v.footprint[3]]);root.patchParam("points",pts)}
       onClicked:function(m){paint(m)}
      }
     }
     Label{Layout.fillWidth:true;Layout.margins:12;wrapMode:Text.WordWrap;color:Theme.secondary;visible:!!root.detailId;text:curve.visible?"在上图拖动控制点，左键追加，右键移除。半径使用 0 至 1 的相对值。":root.terrainMode?"黑色为 0，白色为 1。将字段接到对应输出，构建后可在材质和散点图直接读取。":"字段预览：黑0 / 白1。手绘蒙版节点可点击图像绘制圆盘；范围取当前图的第一个实例。"}
     WorkbenchComboBox {visible:!!root.node(root.detailId)&&root.node(root.detailId).type==="subgraph";Layout.fillWidth:true;Layout.margins:12;model:visible?editor.pcgGraphs.filter(g=>g.id!==root.graphId):[];textRole:"name";valueRole:"id";onActivated:root.patchParam("graph",editor.graphData(currentValue))}
     Label {
      Layout.fillWidth:true;Layout.leftMargin:12;Layout.rightMargin:12;wrapMode:Text.Wrap
      visible:!!parent.current && numericFields.count>0
      text:"拖动数值  ·  Shift 精调 ×0.1  ·  Ctrl 快调 ×10"
      color:Theme.muted;font.pixelSize:11
     }
     Repeater {
      id:numericFields
      // Keep editors alive when the values or node positions change.
      property string keys:{
       const n=root.node(root.detailId)
       if(!n)return ""
       return Object.keys(Object.assign({},root.spec(n.type).parameters,n.parameters))
           .filter(k=>!["uiX","uiY","graph","points"].includes(k)).join("|")
      }
      model:keys?keys.split("|"):[]
      delegate:ColumnLayout {
       id:row
       required property string modelData
       Layout.fillWidth:true;Layout.leftMargin:12;Layout.rightMargin:12
       readonly property var current:root.node(root.detailId)
       readonly property string kind:current?.type||""
       readonly property var fieldValue:current?(current.parameters[modelData]??root.spec(kind).parameters[modelData]):undefined
       readonly property bool blendMode:kind==="combine" && modelData==="mode"
       readonly property bool option:["extend","linear","rawGradient"].includes(modelData)
       readonly property bool material:modelData==="block"||modelData==="under"
       readonly property var sensitivity:root.stepFor(modelData,kind)
       visible:fieldValue!==undefined && !(kind==="combine" && modelData==="softness" && (current?.parameters.mode||0)>1)
       Label {text:root.paramName(row.modelData);color:Theme.secondary}
       Loader {
        Layout.fillWidth:true
        sourceComponent:row.blendMode?modeField:row.option?toggleField:typeof row.fieldValue==="number"?numberField:
                        typeof row.fieldValue==="boolean"?toggleField:textField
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
          } catch(e){root.message="参数格式错误："+e}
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
        WorkbenchCheckBox {checked:!!row.fieldValue;text:"启用";onToggled:root.patchParam(row.modelData,row.option?Number(checked):checked)}
       }
       Loader {
        Layout.fillWidth:true
        active:row.material || row.modelData==="assetId"
        visible:active
        sourceComponent:Component {
         WorkbenchComboBox {
          displayText:row.material?String(row.fieldValue??""):(currentText||"选择结构")
          property bool loaded:false
          onPressedChanged:if(pressed)loaded=true
          model:loaded?(row.material?editor.blockCatalog(""):editor.structureAssets):[]
          textRole:row.material?"title":"name";valueRole:row.material?"name":"id"
          onActivated:root.patchParam(row.modelData,currentValue)
         }
        }
       }
      }
     }
     Label {visible:!root.terrainMode&&!root.detailId;text:visible?"数量："+editor.creationState.scatterCount+" 个散布实例\n生成："+editor.creationState.generatedCells+" 个方块":"";Layout.margins:12;color:Theme.secondary}
    }
   }
  }
  Label {Layout.fillWidth:true;Layout.margins:8;text:canvasView.sourcePin ? (canvasView.over ? (canvasView.compatible(canvasView.sourcePin,canvasView.over) ? "松开连接 · 已占用的输入将被替换" : "端口方向相同或会形成循环") : "松到空白处搜索兼容节点 · Esc 取消") : root.message||"右键添加或拖动平移  ·  滚轮缩放  ·  左键框选  ·  F 聚焦  ·  Ctrl+D 创建副本  ·  Delete 删除";color:Theme.secondary;elide:Text.ElideRight}
 }
 FileDialog{id:heightFile;fileMode:FileDialog.SaveFile;defaultSuffix:"png";nameFilters:["PNG (*.png)"];onAccepted:editor.exportTerrainImage(root.graphId,selectedFile)}
 FileDialog{id:graphFile;title:fileMode===FileDialog.SaveFile?"保存 PCG 图":"导入 PCG 图";nameFilters:["Worldbench PCG (*.wbpcg *.json)"];onRejected:editor.rememberDialogFolder(fileMode===FileDialog.SaveFile?"pcgGraphSave":"pcgGraphImport",currentFolder,true);onAccepted:{editor.rememberDialogFolder(fileMode===FileDialog.SaveFile?"pcgGraphSave":"pcgGraphImport",selectedFile);if(fileMode===FileDialog.OpenFile){let id=editor.importLibraryGraph(selectedFile);if(id)root.graphImported(id)}else editor.creationFile("save_graph",root.graphId,selectedFile)}}
}

