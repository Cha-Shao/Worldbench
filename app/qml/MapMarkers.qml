pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Theme.js" as Theme

Item {
    id: root
    objectName: "mapMarkers"
    signal closeRequested()
    property var controller: editor
    readonly property var scene: controller.mapLayout
    readonly property var regions: scene.regions || []
    readonly property var markers: scene.markers || []
    readonly property var kinds: ["spawn", "place", "region", "biome", "note", "fill"]
    readonly property var names: [qsTr("出生点"), qsTr("地名区域"), qsTr("WorldGuard 圈地"), qsTr("生物群系"), qsTr("普通标记"), qsTr("生成区域")]
    readonly property var inks: ["#ffcc75", "#86c8fa", "#cc9cf4", "#87d897", "#ff9b85", "#75ddce"]
    readonly property var biomes: [
        "minecraft:plains",
        "minecraft:forest",
        "minecraft:taiga",
        "minecraft:birch_forest",
        "minecraft:meadow",
        "minecraft:swamp",
        "minecraft:ocean",
        "minecraft:desert",
        "minecraft:windswept_hills",
        "minecraft:river",
        "minecraft:frozen_ocean",
        "minecraft:frozen_river",
        "minecraft:snowy_plains",
        "minecraft:snowy_slopes",
        "minecraft:mushroom_fields",
        "minecraft:beach",
        "minecraft:jungle",
        "minecraft:deep_ocean",
        "minecraft:stony_shore",
        "minecraft:snowy_beach",
        "minecraft:dark_forest",
        "minecraft:snowy_taiga",
        "minecraft:old_growth_pine_taiga",
        "minecraft:savanna",
        "minecraft:badlands",
        "minecraft:sunflower_plains",
        "minecraft:windswept_gravelly_hills",
        "minecraft:old_growth_birch_forest",
        "minecraft:ice_spikes",
        "minecraft:stony_peaks",
        "minecraft:jagged_peaks",
        "minecraft:frozen_peaks",
        "minecraft:grove",
        "minecraft:mangrove_swamp",
        "minecraft:cherry_grove",
        "minecraft:sparse_jungle",
        "minecraft:wooded_badlands",
        "minecraft:eroded_badlands",
        "minecraft:flower_forest",
        "minecraft:bamboo_jungle",
        "minecraft:old_growth_spruce_taiga",
        "minecraft:windswept_forest",
        "minecraft:windswept_savanna",
        "minecraft:savanna_plateau",
        "minecraft:deep_frozen_ocean",
        "minecraft:cold_ocean",
        "minecraft:deep_cold_ocean",
        "minecraft:lukewarm_ocean",
        "minecraft:deep_lukewarm_ocean",
        "minecraft:warm_ocean",
        "minecraft:the_end",
        "minecraft:nether_wastes",
        "minecraft:deep_dark",
        "minecraft:dripstone_caves",
        "minecraft:lush_caves"
    ]
    readonly property var biomeNames: [
        qsTr("平原"),
        qsTr("森林"),
        qsTr("针叶林"),
        qsTr("桦木森林"),
        qsTr("草甸"),
        qsTr("沼泽"),
        qsTr("海洋"),
        qsTr("沙漠"),
        qsTr("风袭丘陵"),
        qsTr("河流"),
        qsTr("冻洋"),
        qsTr("冻河"),
        qsTr("雪原"),
        qsTr("积雪山坡"),
        qsTr("蘑菇岛"),
        qsTr("沙滩"),
        qsTr("丛林"),
        qsTr("深海"),
        qsTr("石岸"),
        qsTr("积雪沙滩"),
        qsTr("黑森林"),
        qsTr("积雪针叶林"),
        qsTr("原始松木林"),
        qsTr("热带草原"),
        qsTr("恶地"),
        qsTr("向日葵平原"),
        qsTr("风袭沙砾丘陵"),
        qsTr("原始桦木森林"),
        qsTr("冰刺平原"),
        qsTr("裸岩山峰"),
        qsTr("尖峭山峰"),
        qsTr("冰封山峰"),
        qsTr("雪林"),
        qsTr("红树林沼泽"),
        qsTr("樱花树林"),
        qsTr("稀疏丛林"),
        qsTr("疏林恶地"),
        qsTr("风蚀恶地"),
        qsTr("繁花森林"),
        qsTr("竹林"),
        qsTr("原始云杉林"),
        qsTr("风袭森林"),
        qsTr("风袭热带草原"),
        qsTr("热带高原"),
        qsTr("冰冻深海"),
        qsTr("冷水海洋"),
        qsTr("冷水深海"),
        qsTr("温水海洋"),
        qsTr("温水深海"),
        qsTr("暖水海洋"),
        qsTr("末地"),
        qsTr("下界荒地"),
        qsTr("深暗之域"),
        qsTr("溶洞"),
        qsTr("繁茂洞穴")
    ]
    readonly property string tool: kinds[mode.currentIndex] || "spawn"
    readonly property bool pointMode: tool === "spawn" || tool === "note"
    readonly property bool drawPolygon: !pointMode && tool !== "fill" && polygon.checked
    readonly property bool editing: !!draft.id
    readonly property bool guard: draft.kind === "region" || draft.kind === "place"
    readonly property var points: draft.points || []
    readonly property var activePoint: points[vertex] || [0, 0]
    property var draft: ({})
    property bool modified: false
    property int vertex: 0
    property var sketch: []
    property bool authoring: false
    property string message: ""
    property real zoom: 1
    property real panX: 0
    property real panZ: 0
    property bool fitted: false
    property bool sending: false
    function ix(kind) { return Math.max(0, kinds.indexOf(kind)) }
    function wx(x) { return Math.floor((x - plane.width / 2) / zoom + panX) }
    function wz(y) { return Math.floor((y - plane.height / 2) / zoom + panZ) }
    function px(x) { return (x - panX) * zoom + plane.width / 2 }
    function pz(z) { return (z - panZ) * zoom + plane.height / 2 }
    function fitView() {
        if (plane.width < 5 || plane.height < 5 || !regions.length) return
        let x0=Infinity, z0=Infinity, x1=-Infinity, z1=-Infinity
        for (let r of regions) {
            x0=Math.min(x0,r.x); z0=Math.min(z0,r.z)
            x1=Math.max(x1,r.x+r.width); z1=Math.max(z1,r.z+r.depth)
        }
        panX=(x0+x1)/2
        panZ=(z0+z1)/2
        zoom=Math.min((plane.width-20)/Math.max(1,x1-x0),(plane.height-20)/Math.max(1,z1-z0))*.88
        fitted=true
        plane.requestPaint()
    }
    function zoomAt(x,y,factor) {
        let next=Math.max(.002, Math.min(72, zoom*factor))
        panX+=(x-plane.width/2)*(1/zoom-1/next)
        panZ+=(y-plane.height/2)*(1/zoom-1/next)
        zoom=next
        plane.requestPaint()
    }
    function clear() {
        draft={}; sketch=[]; vertex=0; modified=false; authoring=false; message=""
        plane.requestPaint()
    }
    function choose(m) {
        if (modified || sketch.length) {message=qsTr("请先应用或取消正在编辑的标记");return}
        clear()
        draft=JSON.parse(JSON.stringify(m))
        plane.requestPaint()
    }
    function begin() {
        if (modified || sketch.length) {message=qsTr("请先应用或取消正在编辑的标记");return}
        clear()
        authoring=true
        root.forceActiveFocus()
    }
    function change(field,v) {
        if (!editing || draft[field]===v) return
        let copy=Object.assign({},draft)
        copy[field]=v
        draft=copy
        modified=true
        message=""
        plane.requestPaint()
    }
    function setPoint(axis,v) {
        let list=points.slice()
        let pair=activePoint.slice()
        if (pair[axis]===v) return
        pair[axis]=v
        list[vertex]=pair
        change("points",list)
    }
    function startDraft(list) {
        const id="m"+Date.now().toString(36)+Math.random().toString(36).slice(2,7)
        let item={id:id,kind:tool,name:names[mode.currentIndex],points:list,priority:0}
        if (tool==="spawn") {
            for (let m of markers) if(m.kind==="spawn") {
                item=Object.assign({},m,{points:list})
                delete item.y
                break
            }
        }
        if (tool==="region" || tool==="place") {
            item.regionId="wb_"+id; item.minY=-64; item.maxY=319; item.protect=(tool==="region")
        }
        if (tool==="biome") item.biome=biomes[0]
        if (tool==="fill") item.mode=(scene.outside==="ocean" ? "void" : "ocean")
        sketch=[]; authoring=false; message=""; vertex=0
        draft=item; modified=true
        plane.requestPaint()
    }
    function finishPolygon() {
        if (sketch.length<3) {message=qsTr("多边形至少需要三个顶点");return}
        startDraft(sketch.slice())
    }
    function commit(remove) {
        if (!editing || sending) return
        root.forceActiveFocus()
        let list=markers.slice()
        let index=list.findIndex(m=>m.id===draft.id)
        if (remove && index<0) {clear();return}
        if (remove) list.splice(index,1)
        else if(index>=0) list[index]=draft
        else list.push(draft)
        const payload=Object.assign({},scene,{markers:list})
        sending=true
        const ok=controller.updateMapLayout(payload)
        sending=false
        if (!ok) {message=qsTr("标记未保存，请检查名称、顶点或出生点");return}
        clear()
    }
    function hit(m,x,z) {
        const p=m.points
        if (p.length===1) return Math.hypot(x-p[0][0],z-p[0][1])*zoom<=10
        if (p.length===2) return x>=Math.min(p[0][0],p[1][0]) && x<=Math.max(p[0][0],p[1][0]) &&
                z>=Math.min(p[0][1],p[1][1]) && z<=Math.max(p[0][1],p[1][1])
        let inside=false
        for(let i=0,j=p.length-1;i<p.length;j=i++) {
            if ((p[i][1]>z)!==(p[j][1]>z) &&
                x<(p[j][0]-p[i][0])*(z-p[i][1])/(p[j][1]-p[i][1])+p[i][0]) inside=!inside
        }
        return inside
    }
    onSceneChanged: {
        if (!sending && fitted) clear()
        if (visible && !fitted) Qt.callLater(fitView)
        if (plane) plane.requestPaint()
    }
    onVisibleChanged: if(visible) { clear();Qt.callLater(fitView) }
    Component.onCompleted: if (visible) Qt.callLater(fitView)
    Keys.onEscapePressed: {
        if (editing || authoring) clear()
        else closeRequested()
    }

    Rectangle { anchors.fill: parent; color: Theme.window }
    MouseArea { anchors.fill: parent;acceptedButtons: Qt.AllButtons;onWheel: e=>e.accepted=true }
    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 7
            spacing: 5
            Label {text: qsTr("标记");color: Theme.text;font.bold: true}
            WorkbenchComboBox {
                id: mode
                objectName: "markerType"
                Layout.preferredWidth: 155
                model: root.names
                enabled: !root.modified && !root.sketch.length
                onActivated: root.begin()
            }
            WorkbenchCheckBox {
                id: polygon
                text: qsTr("多边形")
                enabled: !root.sketch.length && !root.modified
                visible: !root.pointMode && root.tool!=="fill"
            }
            WorkbenchButton {
                objectName: "markerCreate"
                text: qsTr("绘制")
                checked: root.authoring
                enabled: !root.modified && !root.sketch.length
                onClicked: root.begin()
            }
            WorkbenchButton {
                visible: root.sketch.length>0
                text: qsTr("撤点")
                onClicked: {root.sketch=root.sketch.slice(0,-1);plane.requestPaint()}
            }
            WorkbenchButton {
                primary: true
                visible: root.sketch.length>0
                enabled: root.sketch.length>=3
                text: qsTr("闭合")
                onClicked: root.finishPolygon()
            }
            Item {Layout.fillWidth:true}
            WorkbenchButton {text:qsTr("全图");onClicked:root.fitView()}
            WorkbenchButton {
                text: root.modified || root.authoring ? qsTr("取消") : qsTr("返回视口")
                onClicked: {if(root.modified || root.authoring)root.clear(); else root.closeRequested()}
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0
            Canvas {
                id: plane
                objectName: "markerCanvas"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 40
                clip: true
                onWidthChanged: {if(!root.fitted)Qt.callLater(root.fitView); requestPaint()}
                onHeightChanged: {if(!root.fitted)Qt.callLater(root.fitView); requestPaint()}
                onPaint: {
                    const ctx=getContext("2d")
                    ctx.reset()
                    ctx.fillStyle="#192025"
                    ctx.fillRect(0,0,width,height)
                    let unit=16
                    while(unit*root.zoom<36) unit*=2
                    ctx.lineWidth=1; ctx.strokeStyle="#303d45"
                    ctx.beginPath()
                    for(let i=Math.floor(root.wx(0)/unit)*unit;i<root.wx(width)+1;i+=unit) {
                        ctx.moveTo(root.px(i),0);ctx.lineTo(root.px(i),height)
                    }
                    for(let j=Math.floor(root.wz(0)/unit)*unit;j<root.wz(height)+1;j+=unit) {
                        ctx.moveTo(0,root.pz(j));ctx.lineTo(width,root.pz(j))
                    }
                    ctx.stroke()
                    ctx.font="12px "+Qt.application.font.family
                    for (let r of root.regions) {
                        const x=root.px(r.x), y=root.pz(r.z), w=r.width*root.zoom, h=r.depth*root.zoom
                        if (x>width || y>height || x+w<0 || y+h<0) continue
                        ctx.fillStyle=r.unloaded?"#29323a":"#374749"
                        ctx.strokeStyle="#658080"
                        ctx.fillRect(x,y,w,h);ctx.strokeRect(x,y,w,h)
                        ctx.fillStyle="#9abbbe"
                        if(w>110 && h>34) ctx.fillText(r.name || "",x+9,y+18,Math.max(1,w-18))
                    }
                    function paintMark(m,selected,open) {
                        const points=m.points
                        if(!points || !points.length) return
                        const color=root.inks[root.ix(m.kind)]
                        ctx.save()
                        ctx.lineWidth=selected?2.5:1.5;ctx.strokeStyle=color;ctx.fillStyle=color
                        const left=root.px(points[0][0]+.5), top=root.pz(points[0][1]+.5)
                        ctx.beginPath()
                        if(points.length===1 && !open) ctx.arc(left,top,6,0,Math.PI*2)
                        else if(points.length===2 && !open) {
                            const x0=Math.min(points[0][0],points[1][0]),z0=Math.min(points[0][1],points[1][1])
                            ctx.rect(root.px(x0),root.pz(z0),root.zoom*(1+Math.abs(points[1][0]-points[0][0])),
                                     root.zoom*(1+Math.abs(points[1][1]-points[0][1])))
                        } else {
                            ctx.moveTo(left,top)
                            for (let i=1;i<points.length;i++)ctx.lineTo(root.px(points[i][0]+.5),root.pz(points[i][1]+.5))
                            if(open) ctx.lineTo(mouse.mouseX,mouse.mouseY)
                            else ctx.closePath()
                        }
                        if(!open) {
                            ctx.globalAlpha=points.length===1?1:selected ? .28 : .13
                            ctx.fill();ctx.globalAlpha=1
                        }
                        ctx.stroke()
                        if(selected) for(let i=0;i<points.length;i++) {
                            ctx.fillStyle=i===root.vertex?"#ffffff":color
                            ctx.fillRect(root.px(points[i][0]+.5)-4,root.pz(points[i][1]+.5)-4,8,8)
                        }
                        if(m.name && (selected || root.markers.length<120)) {
                            ctx.fillStyle=color
                            ctx.fillText(m.name,left+9,top-7,160)
                        }
                        ctx.restore()
                    }
                    for(let m of root.markers) if(m.id!==root.draft.id) paintMark(m,false,false)
                    if(root.editing) paintMark(root.draft,true,false)
                    if(root.sketch.length) paintMark({points:root.sketch,kind:root.tool},true,true)
                    if(mouse.preview.length) paintMark({points:mouse.preview,kind:root.tool},true,false)
                }

                MouseArea {
                    id: mouse
                    anchors.fill: parent
                    hoverEnabled: true
                    preventStealing: true
                    acceptedButtons: Qt.LeftButton|Qt.MiddleButton|Qt.RightButton
                    cursorShape: panning ? Qt.ClosedHandCursor : root.authoring ? Qt.CrossCursor : Qt.ArrowCursor
                    property bool panning: false
                    property bool dragging: false
                    property real lastX
                    property real lastY
                    property var preview: []
                    function cursor(x,y) {return [root.wx(x),root.wz(y)]}
                    function rectangle(a,b) {
                        if(root.tool!=="fill")return [a,b]
                        return [[Math.floor(Math.min(a[0],b[0])/16)*16,Math.floor(Math.min(a[1],b[1])/16)*16],
                                [Math.floor(Math.max(a[0],b[0])/16)*16+15,Math.floor(Math.max(a[1],b[1])/16)*16+15]]
                    }
                    property var startPoint
                    onPressed: e=>{
                        root.forceActiveFocus()
                        if (e.button===Qt.MiddleButton || e.button===Qt.RightButton) {
                            lastX=e.x; lastY=e.y; panning=true;return
                        }
                        const p=cursor(e.x,e.y)
                        if (root.authoring) {
                            if(root.pointMode) root.startDraft([p])
                            else if(root.drawPolygon) {
                                if(root.sketch.length>2 && Math.hypot(root.px(root.sketch[0][0]+.5)-e.x,
                                                                    root.pz(root.sketch[0][1]+.5)-e.y)<8) root.finishPolygon()
                                else if(root.sketch.length<256) root.sketch=root.sketch.concat([p])
                                else root.message=qsTr("最多 256 个顶点")
                            } else {
                                startPoint=p
                                preview=rectangle(p,p)
                            }
                        } else {
                            for(let i=0;i<root.points.length;i++) {
                                let a=root.points[i]
                                if(Math.hypot(root.px(a[0]+.5)-e.x,root.pz(a[1]+.5)-e.y)<=9) {
                                    root.vertex=i;dragging=true;plane.requestPaint();return
                                }
                            }
                            if(!root.modified) {
                                let selected=null
                                for(let j=root.markers.length-1;j>=0;j--)
                                    if(root.hit(root.markers[j],p[0],p[1])){selected=root.markers[j];break}
                                if(selected) root.choose(selected)
                                else root.clear()
                            }
                        }
                        plane.requestPaint()
                    }
                    onPositionChanged: e=>{
                        if(panning) {
                            root.panX-=(e.x-lastX)/root.zoom; root.panZ-=(e.y-lastY)/root.zoom
                            lastX=e.x; lastY=e.y
                        } else if (preview.length) preview=rectangle(startPoint,cursor(e.x,e.y))
                        else if (dragging && root.editing) {
                            let ps=root.points.slice()
                            ps[root.vertex]=cursor(e.x,e.y)
                            root.change("points",ps)
                        } else if(!root.sketch.length) return
                        plane.requestPaint()
                    }
                    onReleased: e=>{
                        panning=false;dragging=false
                        if(preview.length) {
                            if(root.authoring) root.startDraft(rectangle(startPoint,cursor(e.x,e.y)))
                            preview=[]
                            plane.requestPaint()
                        }
                    }
                    onCanceled:{panning=false;dragging=false;preview=[];plane.requestPaint()}
                    onWheel: e=>root.zoomAt(e.x,e.y,Math.pow(1.2,e.angleDelta.y/120))
                }
                Rectangle {
                    anchors.margins:10
                    anchors.left:parent.left
                    anchors.bottom:parent.bottom
                    width:hint.implicitWidth+16
                    height:26
                    radius:3;color:"#cf1b2024"
                    Text {id:hint; anchors.centerIn:parent;color:Theme.text
                        text:"X "+root.wx(mouse.mouseX)+"    Z "+root.wz(mouse.mouseY)+"    ·    "+qsTr("北 ↑")}
                }
            }
            Rectangle {
                color: Theme.panel
                Layout.fillHeight: true
                Layout.preferredWidth: Math.max(202,Math.min(288,root.width*.36))
                ColumnLayout {
                    anchors.fill:parent
                    anchors.margins:10
                    spacing:6
                    Label {
                        color: Theme.text;font.bold:true
                        text:root.editing ? root.names[root.ix(root.draft.kind)] : qsTr("场景标记")+"  ·  "+root.markers.length
                    }
                    WorkbenchTextField {
                        id: search
                        visible: !root.editing
                        placeholderText: qsTr("查找名称或区域 ID")
                        Layout.fillWidth:true
                    }
                    ListView {
                        visible: !root.editing
                        Layout.fillWidth:true; Layout.fillHeight:true; clip:true
                        ScrollBar.vertical: WorkbenchScrollBar {}
                        model: search.text ? root.markers.filter(m=>(m.name+" "+(m.regionId || "")).toLowerCase().indexOf(search.text.trim().toLowerCase())>=0) : root.markers
                        delegate: ItemDelegate {
                            id: entry
                            required property var modelData
                            width:ListView.view.width-10
                            height:44
                            hoverEnabled: true
                            background: Rectangle { color: entry.hovered?Theme.hover:"transparent";radius:3 }
                            contentItem:Column {
                                Label {text:entry.modelData.name;textFormat:Text.PlainText;color:Theme.text;elide:Text.ElideRight;width:parent.width}
                                Label {
                                    text:root.names[root.ix(entry.modelData.kind)]+"   ·   "+entry.modelData.points[0].join(", ")
                                    color:root.inks[root.ix(entry.modelData.kind)];font.pixelSize:11
                                }
                            }
                            onClicked:{
                                root.choose(modelData)
                                if(root.editing) {
                                    root.panX=modelData.points[0][0];root.panZ=modelData.points[0][1]
                                    plane.requestPaint()
                                }
                            }
                        }
                        Label {
                            anchors.centerIn:parent
                            visible:!parent.count
                            color:Theme.secondary
                            text:search.text ? qsTr("无匹配标记") : qsTr("选择类型并点击绘制")
                        }
                    }
                    Flickable {
                        id:scroll
                        visible:root.editing
                        Layout.fillWidth:true; Layout.fillHeight:true
                        clip:true;contentWidth:width;contentHeight:fields.implicitHeight
                        boundsBehavior:Flickable.StopAtBounds
                        ScrollBar.vertical:WorkbenchScrollBar {}
                        onVisibleChanged:if(visible)contentY=0
                        ColumnLayout {
                            id:fields
                            width:scroll.width-13
                            spacing:6
                            WorkbenchTextField {
                                objectName:"markerName"
                                maximumLength:128
                                text:root.draft.name || ""
                                placeholderText:qsTr("名称")
                                Layout.fillWidth:true
                                onTextEdited:root.change("name",text)
                            }
                            RowLayout {
                                visible:root.points.length>1
                                Label{text:qsTr("顶点");color:Theme.secondary}
                                WorkbenchSpinBox {
                                    from:1;to:Math.max(1,root.points.length)
                                    value:root.vertex+1
                                    Layout.fillWidth:true
                                    onValueModified:{root.vertex=value-1;plane.requestPaint()}
                                }
                                Label {text:"/ "+root.points.length;color:Theme.secondary}
                            }
                            Repeater {
                                model: ["X","Z"]
                                delegate: RowLayout {
                                    required property int index
                                    required property string modelData
                                    Label {text:modelData;color:Theme.secondary}
                                    WorkbenchSpinBox {
                                        from:-29999984;to:29999984;value:root.activePoint[index]
                                        Layout.fillWidth:true
                                        onValueModified:root.setPoint(index,value)
                                    }
                                }
                            }
                            RowLayout {
                                visible: root.draft.kind==="spawn"
                                WorkbenchCheckBox {
                                    text: qsTr("贴地")
                                    checked: root.draft.y===undefined
                                    onToggled: {
                                        if(checked) {
                                            let m=Object.assign({},root.draft)
                                            delete m.y;root.draft=m;root.modified=true
                                        } else root.change("y",64)
                                    }
                                }
                                Label {text:"Y";color:Theme.secondary}
                                WorkbenchSpinBox {
                                    enabled: root.draft.y!==undefined
                                    Layout.fillWidth:true
                                    from:-63;to:318
                                    value:root.draft.y===undefined?64:root.draft.y
                                    onValueModified:root.change("y",value)
                                }
                            }
                            RowLayout {
                                visible:root.draft.kind==="spawn"
                                Label {text:qsTr("朝向 °");color:Theme.secondary}
                                WorkbenchSpinBox {
                                    from:-180;to:180;value:root.draft.yaw || 0
                                    Layout.fillWidth:true
                                    onValueModified:root.change("yaw",value)
                                }
                            }
                            Label {
                                visible:root.draft.kind==="spawn";wrapMode:Text.WordWrap;Layout.fillWidth:true
                                text:qsTr("全场景仅一个出生点。脚下需有实心方块，上方需两格净空。朝南为 0°。")
                                color:Theme.muted
                            }
                            WorkbenchTextField {
                                visible:root.draft.kind==="note";text:root.draft.note || ""
                                maximumLength:512;placeholderText:qsTr("备注，仅工程保存")
                                Layout.fillWidth:true
                                onTextEdited:root.change("note",text)
                            }
                            RowLayout {
                                visible:root.editing && root.points.length>1
                                Label {text:qsTr("优先级");color:Theme.secondary}
                                WorkbenchSpinBox {
                                    from:-1000000;to:1000000;value:root.draft.priority || 0
                                    Layout.fillWidth:true
                                    onValueModified:root.change("priority",value)
                                }
                            }
                            WorkbenchComboBox {
                                Layout.fillWidth:true
                                model:root.biomeNames
                                visible:root.draft.kind==="biome"
                                currentIndex:Math.max(0,root.biomes.indexOf(root.draft.biome))
                                onActivated:root.change("biome",root.biomes[currentIndex])
                            }
                            Label {
                                visible:root.draft.kind==="biome";Layout.fillWidth:true;wrapMode:Text.Wrap
                                text:(root.draft.biome || "")+"\n"+qsTr("导出按 4 × 4 格中心采样，覆盖整列。优先级相同时后添加的标记生效。")
                                color:Theme.muted
                            }
                            WorkbenchComboBox {
                                Layout.fillWidth:true
                                visible:root.draft.kind==="fill"
                                model:root.scene.outside==="vanilla" ? [qsTr("虚空"),qsTr("海洋"),qsTr("原版种子")] : [qsTr("虚空"),qsTr("海洋")]
                                currentIndex:Math.max(0,["void","ocean","vanilla"].indexOf(root.draft.mode))
                                onActivated:root.change("mode",["void","ocean","vanilla"][currentIndex])
                            }
                            Label {
                                visible:root.draft.kind==="fill";Layout.fillWidth:true;wrapMode:Text.WordWrap
                                color:Theme.muted
                                text:qsTr("仅填充地图边界内的空白区，向外对齐 16 格。已编辑分区始终优先。")
                            }
                            Label {visible:root.guard;text:qsTr("区域 ID");color:Theme.secondary}
                            WorkbenchTextField {
                                visible:root.guard;maximumLength:64;text:root.draft.regionId || ""
                                placeholderText:qsTr("英文字母、数字、_ 和 -")
                                Layout.fillWidth:true
                                onTextEdited:root.change("regionId",text)
                            }
                            Repeater {
                                model:["minY","maxY"]
                                delegate: RowLayout {
                                    required property int index
                                    required property string modelData
                                    visible:root.guard
                                    Label {text:index===0?qsTr("最低 Y"):qsTr("最高 Y");color:Theme.secondary}
                                    WorkbenchSpinBox {
                                        Layout.fillWidth:true
                                        from:-64;to:319
                                        value:root.draft[modelData]===undefined?(index===0?-64:319):root.draft[modelData]
                                        onValueModified:root.change(modelData,value)
                                    }
                                }
                            }
                            WorkbenchCheckBox {
                                visible:root.guard;text:qsTr("启用本区域建筑保护")
                                checked:root.draft.protect===undefined ? root.draft.kind==="region" : root.draft.protect
                                onToggled:root.change("protect",checked)
                            }
                            Repeater {
                                model:["greeting","subtitle","farewell"]
                                delegate: WorkbenchTextField {
                                    required property int index
                                    required property string modelData
                                    visible:root.guard;Layout.fillWidth:true
                                    maximumLength:512
                                    placeholderText:[root.draft.kind==="place"?qsTr("进入标题，默认使用名称"):qsTr("进入标题"),
                                                     qsTr("进入副标题"),qsTr("离开标题")][index]
                                    text:root.draft[modelData] || ""
                                    onTextEdited:root.change(modelData,text)
                                }
                            }
                            Label {
                                visible:root.guard;Layout.fillWidth:true;wrapMode:Text.WordWrap
                                color:Theme.muted
                                text:qsTr("导出到存档内 WorldGuard/regions.yml。选区导出仅包含完整落入导出区块的区域。")
                            }
                            WorkbenchButton {
                                text:qsTr("跳转至此位置")
                                Layout.fillWidth:true
                                enabled:!root.modified
                                onClicked:{
                                    if(root.controller.cameraController)root.controller.cameraController.jumpTo(root.activePoint[0],root.activePoint[1])
                                    root.closeRequested()
                                }
                            }
                        }
                    }
                    RowLayout {
                        visible:root.editing
                        Layout.fillWidth:true
                        WorkbenchButton {
                            visible:root.markers.some(m=>m.id===root.draft.id)
                            text:qsTr("删除")
                            onClicked:root.commit(true)
                        }
                        Item {Layout.fillWidth:true}
                        WorkbenchButton {text:qsTr("取消");onClicked:root.clear()}
                        WorkbenchButton {
                            objectName:"markerApply";text:qsTr("应用");primary:true
                            enabled:root.modified && !!String(root.draft.name || "").trim()
                            onClicked:root.commit(false)
                        }
                    }
                }
            }
        }
        Label {
            Layout.fillWidth:true; Layout.margins:7
            elide:Text.ElideRight
            color:root.message ? Theme.warning : Theme.secondary
            text:root.message || (root.authoring ?
                  (root.pointMode ? qsTr("单击地图放置") : root.drawPolygon ? qsTr("单击添加顶点，点击起点闭合") : qsTr("左键拖出矩形")) :
                  qsTr("单击选中标记，拖动顶点调整范围")) + "   ·   " + qsTr("中键或右键平移，滚轮缩放")
        }
    }
}
