pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Theme.js" as Theme

ColumnLayout {
    id:root
    required property var style
    required property var controller
    property int tool:0
    property string brush:"minecraft:dirt_path"
    property int probability:100
    signal committed(var samples)

    readonly property int cols:style.width||1
    readonly property int rows:style.length||1
    readonly property string assetId:style.id||""
    readonly property var points:{
        const cells={}
        for(const point of style.samples||[])cells[point.z*cols+point.x]=point
        return cells
    }
    function preset(edges){
        const cells=Object.assign({},points)
        for(let z=0;z<rows;z++){
            for(let x=0;x<cols;x++){
                const key=z*cols+x
                if(edges){
                    const band=Math.min(x,cols-1-x)
                    if(band>=Math.min(2,Math.floor(cols/2)))continue
                    const point=cells[key]||{x:x,z:z,block:style.surface,chance:100}
                    cells[key]=Object.assign({},point,{chance:Math.min(point.chance,band===0?35:75)})
                }else if(z===rows-1 || (rows>5 && z===rows-2)){
                    cells[key]={x:x,z:z,block:"minecraft:air",chance:0}
                }
            }
        }
        committed(Object.values(cells))
    }
    onAssetIdChanged:if(grid){grid.fit();grid.cancel();tool=0}
    onColsChanged:if(grid)grid.fit()
    onRowsChanged:if(grid)grid.fit()
    onVisibleChanged:if(!visible && grid)grid.cancel()
    RowLayout {
        Layout.fillWidth:true
        Repeater {
            model:[qsTr("涂绘"),qsTr("留空"),qsTr("恢复默认")]
            delegate:WorkbenchButton {
                required property int index
                required property var modelData
                objectName:"roadBrushTool"+index
                checked:root.tool===index
                text:modelData
                onClicked:root.tool=index
            }
        }
        Item {Layout.fillWidth:true}
        WorkbenchButton {
            objectName:"roadBrokenEdges";text:qsTr("破碎边缘");enabled:root.cols>=2
            ToolTip.visible:hovered;ToolTip.text:qsTr("将两侧最外一列的铺设概率降至 35%，第二列降至 75%。")
            onClicked:root.preset(true)
        }
        WorkbenchButton {
            objectName:"roadInterval";text:qsTr("间断路面");enabled:root.rows>1
            ToolTip.visible:hovered;ToolTip.text:qsTr("每个重复段末尾留出一到两行原地表。")
            onClicked:root.preset(false)
        }
        WorkbenchButton {
            objectName:"roadResetPattern";text:qsTr("重置图案");enabled:!!root.style.samples?.length
            onClicked:root.committed([])
        }
    }
    Rectangle {
        Layout.fillWidth:true;Layout.fillHeight:true
        color:Theme.field;clip:true
        Canvas {
            id:grid;objectName:"roadSampleGrid"
            anchors.fill:parent
            property real zoom:1
            property real shiftX:0
            property real shiftY:0
            property var cache:({})
            property var stroke:null
            readonly property real step:zoom*Math.max(1,Math.min((width-72)/root.cols,(height-64)/root.rows,110))
            readonly property real ox:(width-step*root.cols)/2+shiftX
            readonly property real oy:(height-step*root.rows)/2+shiftY
            readonly property var cells:stroke||root.points
            onStepChanged:requestPaint()
            onOxChanged:requestPaint()
            onOyChanged:requestPaint()
            onCellsChanged:requestPaint()
            onVisibleChanged:if(visible)requestPaint()
            onImageLoaded:requestPaint()
            function cancel(){stroke=null}
            function fit(){zoom=1;shiftX=0;shiftY=0}
            function clearCache(){
                for(const id in cache){
                    const image=cache[id].thumbnail
                    if(image)unloadImage(image)
                }
                cache={}
                requestPaint()
            }
            Connections {
                target:root.controller
                function onCatalogChanged(){grid.clearCache()}
            }
            Connections {
                target:root
                function onAssetIdChanged(){grid.clearCache()}
                function onStyleChanged(){grid.requestPaint()}
            }
            function tile(block){
                if(!cache[block]){
                    const ref=root.controller.materialReference(block)
                    cache[block]={color:ref.color||"#777777",thumbnail:ref.thumbnail}
                    if(ref.thumbnail&&!isImageLoaded(ref.thumbnail))loadImage(ref.thumbnail)
                }
                return cache[block]
            }
            onPaint:{
                const c=getContext("2d")
                c.reset()
                c.clearRect(0,0,width,height)
                if(!root.style.surface || width<1 || height<1)return
                const d=step, x0=Math.max(0,Math.floor(-ox/d)),z0=Math.max(0,Math.floor(-oy/d))
                const x1=Math.min(root.cols,Math.ceil((width-ox)/d)),z1=Math.min(root.rows,Math.ceil((height-oy)/d))
                c.font="11px sans-serif"
                c.textAlign="center"
                c.textBaseline="middle"
                for(let z=z0;z<z1;z++){
                    const y=oy+z*d
                    for(let x=x0;x<x1;x++){
                        const left=ox+x*d, point=cells[z*root.cols+x]
                        const block=point?point.block:root.style.surface
                        const chance=point?point.chance:100
                        const hole=!block || block==="minecraft:air" || !chance
                        const inset=d>=8?1:0, size=d-inset
                        if(hole){
                            c.fillStyle="#34463e"
                            c.fillRect(left,y,size,size)
                            c.strokeStyle="#779b85"
                            c.beginPath();c.moveTo(left+size*.15,y+size*.85)
                            c.lineTo(left+size*.85,y+size*.15);c.stroke()
                            continue
                        }
                        const mat=tile(block)
                        c.globalAlpha=.25+.75*chance/100
                        c.fillStyle=mat.color
                        c.fillRect(left,y,size,size)
                        if(d>=7 && mat.thumbnail && isImageLoaded(mat.thumbnail))
                            c.drawImage(mat.thumbnail,left,y,size,size)
                        c.globalAlpha=1
                        if(point && d>=10){
                            c.fillStyle=chance===100?Theme.accent:Theme.warning
                            c.fillRect(left,y,Math.max(2,size*chance/100),Math.min(3,size/6))
                        }
                        if(chance<100 && d>=38){
                            c.fillStyle="#bb151515";c.fillRect(left+(size-34)/2,y+(size-18)/2,34,18)
                            c.fillStyle="#ffffff";c.fillText(chance+"%",left+size/2,y+size/2)
                        }
                    }
                }
                if(d>=18){
                    c.fillStyle=Theme.secondary
                    for(let i=x0;i<x1;++i)c.fillText(String(i+1),ox+(i+.5)*d,oy-14)
                    for(let j=z0;j<z1;++j)c.fillText(String(j+1),ox-16,oy+(j+.5)*d)
                }
            }
            function dab(x,z,mode){
                if(!stroke || x<0 || z<0 || x>=root.cols || z>=root.rows)return
                const key=z*root.cols+x
                if(mode===2)delete stroke[key]
                else stroke[key]={x:x,z:z,block:mode===1?"minecraft:air":root.brush,chance:mode===1?0:root.probability}
            }
            MouseArea {
                id:pointer;anchors.fill:parent;hoverEnabled:true
                enabled:!!root.assetId&&!root.controller.commandBusy
                acceptedButtons:Qt.LeftButton|Qt.RightButton|Qt.MiddleButton
                cursorShape:panning?Qt.ClosedHandCursor:Qt.CrossCursor
                readonly property int col:Math.floor((mouseX-grid.ox)/grid.step)
                readonly property int row:Math.floor((mouseY-grid.oy)/grid.step)
                readonly property bool overCell:containsMouse && col>=0 && row>=0 && col<root.cols && row<root.rows
                property bool panning:false
                property int mode:0
                property point last
                onWheel:e=>{
                    if(pressed)return
                    const next=Math.min(20,Math.max(1,grid.zoom*Math.pow(1.25,e.angleDelta.y/120)))
                    const ratio=next/grid.zoom
                    grid.shiftX=(e.x-width/2)*(1-ratio)+grid.shiftX*ratio
                    grid.shiftY=(e.y-height/2)*(1-ratio)+grid.shiftY*ratio
                    grid.zoom=next
                    if(next===1)grid.fit()
                }
                onPressed:m=>{
                    panning=m.button===Qt.MiddleButton
                    if(panning){last=Qt.point(m.x,m.y);return}
                    const x=Math.floor((m.x-grid.ox)/grid.step),z=Math.floor((m.y-grid.oy)/grid.step)
                    if(x<0 || z<0 || x>=root.cols || z>=root.rows){m.accepted=false;return}
                    last=Qt.point(x,z)
                    mode=m.button===Qt.RightButton?2:root.tool
                    grid.stroke=Object.assign({},root.points)
                    grid.dab(x,z,mode)
                    grid.requestPaint()
                }
                onPositionChanged:m=>{
                    if(!pressed)return
                    if(panning){
                        grid.shiftX+=m.x-last.x;grid.shiftY+=m.y-last.y
                        last=Qt.point(m.x,m.y)
                        return
                    }
                    if(!grid.stroke)return
                    const x=Math.floor((m.x-grid.ox)/grid.step),z=Math.floor((m.y-grid.oy)/grid.step)
                    const dx=x-last.x,dz=z-last.y,count=Math.min(256,Math.max(Math.abs(dx),Math.abs(dz)))
                    if(!count)return
                    for(let i=1;i<=count;i++)
                        grid.dab(Math.round(last.x+dx*i/count),Math.round(last.y+dz*i/count),mode)
                    last=Qt.point(x,z)
                    grid.requestPaint()
                }
                onCanceled:{panning=false;grid.cancel()}
                onReleased:{
                    panning=false
                    const cells=grid.stroke
                    grid.cancel()
                    if(cells)root.committed(Object.values(cells))
                }
                Rectangle {
                    visible:pointer.overCell&&!pointer.panning
                    x:grid.ox+pointer.col*grid.step;y:grid.oy+pointer.row*grid.step
                    width:grid.step;height:grid.step
                    color:"#22ffffff";border.color:"white";border.width:2
                }
            }
        }
    }
    RowLayout {
        Layout.fillWidth:true
        WorkbenchButton {text:Math.round(grid.zoom*100)+"%";flat:true;onClicked:grid.fit()
            ToolTip.visible:hovered;ToolTip.text:qsTr("滚轮缩放，中键平移，点击恢复全图")
        }
        Label {
            color:Theme.secondary;Layout.fillWidth:true;elide:Text.ElideRight
            text:{
                if(!pointer.overCell)return qsTr("横向为路宽，向下沿路重复。右键恢复默认材质。")
                const p=grid.cells[pointer.row*root.cols+pointer.col]
                const prefix=qsTr("第 %1 列 · 第 %2 行    ").arg(pointer.col+1).arg(pointer.row+1)
                if(p && (!p.block || p.block==="minecraft:air" || !p.chance))return prefix+qsTr("保留地表")
                return prefix+(p?p.block:root.style.surface)+"  "+(p?p.chance:100)+"%"
            }
        }
        Label {text:qsTr("%1 × %2 格").arg(root.cols).arg(root.rows);color:Theme.secondary}
    }
}
