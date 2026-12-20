import QtQuick
import QtQuick.Controls
import "Theme.js" as Theme

Canvas {
    id:view
    required property var section
    property bool editable:false
    property int tool:0
    property string brush:""
    property var stroke:null
    property var colors:({})
    readonly property var dataRow:stroke || section || ({})
    readonly property int cols:(dataRow.width||1)+2*(dataRow.bank||0)
    readonly property int rows:(dataRow.depth||1)+(dataRow.bedLayers||1)
    property real zoom:1
    property real shiftX:0
    property real shiftY:0
    function fit(){zoom=1;shiftX=0;shiftY=0}
    readonly property real dx:editable?zoom*Math.min((width-32)/cols,(height-32)/rows):width/cols
    readonly property real dy:editable?dx:(height-8)/rows
    readonly property real ox:(width-cols*dx)/2+shiftX
    readonly property real oy:(height-rows*dy)/2+shiftY
    onOxChanged:requestPaint()
    onOyChanged:requestPaint()
    onZoomChanged:requestPaint()
    signal committed(var changes)
    onSectionChanged:{
        if(!pointer.pressed)stroke=null
        requestPaint()
    }
    onVisibleChanged:if(visible)requestPaint()
    onWidthChanged:requestPaint()
    onHeightChanged:requestPaint()
    onStrokeChanged:requestPaint()
    onToolChanged:requestPaint()
    function bandAt(i){return Math.floor(Math.abs(2*i+1-dataRow.width)/2)}
    function depthAt(b) {
        const s=dataRow
        const d=(2*b+(s.width%2?0:1))/s.width
        return s.depths?.[b]??Math.max(1,Math.round(s.depth*(1-d*d*d)))
    }
    function tint(id,fallback) {
        if(!id)return fallback
        if(!colors[id]){
            const ref=editor.materialReference(id)
            colors[id]=ref.color||fallback
            if(ref.thumbnail){
                colors[id+"#image"]=ref.thumbnail
                if(!isImageLoaded(ref.thumbnail))loadImage(ref.thumbnail)
            }
        }
        return colors[id]
    }
    Connections {
        target:editor
        function onCatalogChanged(){view.colors=({});view.requestPaint()}
    }
    onImageLoaded:requestPaint()
    function cell(c,x,y,id,defaultColor) {
        c.fillStyle=tint(id,defaultColor)
        c.fillRect(x,y,dx+.25,dy+.25)
        const image=colors[id+"#image"]
        if(image && dx>=5 && dy>=5 && isImageLoaded(image))c.drawImage(image,x+1,y+1,dx-2,dy-2)
    }
    onPaint:{
        const c=getContext("2d"),s=dataRow
        c.reset();c.clearRect(0,0,width,height)
        if(!s.width || dx<=0 || dy<=0)return
        c.fillStyle="#35393d";c.fillRect(ox,oy,cols*dx,rows*dy)
        for(let i=-s.bank;i<s.width+s.bank;i++){
            const x=ox+(i+s.bank)*dx
            if(i<0||i>=s.width){
                cell(c,x,oy,s.shore,s.shore?"#dbb777":"#78946a")
                continue
            }
            const b=bandAt(i),depth=depthAt(b)
            const side=s.side && b+(s.width%2?0:.5)>=Math.max(.75,s.width/2-s.sideWidth)
            c.fillStyle="#225e83";c.fillRect(x,oy,dx+.25,depth*dy)
            c.fillStyle="#83d6ed";c.fillRect(x,oy,dx+.25,Math.min(2,dy))
            for(let layer=0;layer<s.bedLayers;layer++){
                const paint=s.paint?.[b*16+layer]
                cell(c,x,oy+(depth+layer)*dy,paint||(side?s.side:s.bed),side?"#a5adb8":"#ae805d")
            }
        }
        if(editable && dx>6){
            c.strokeStyle="#50202429";c.lineWidth=1;c.beginPath()
            for(let i=0;i<=cols;i++){c.moveTo(ox+i*dx,oy);c.lineTo(ox+i*dx,oy+rows*dy)}
            for(let j=0;j<=rows;j++){c.moveTo(ox,oy+j*dy);c.lineTo(ox+cols*dx,oy+j*dy)}
            c.stroke()
            c.strokeStyle="#88c4d9e8";c.setLineDash([4,4]);c.beginPath()
            c.moveTo(ox+cols*dx/2,oy-12);c.lineTo(ox+cols*dx/2,oy+rows*dy+12);c.stroke()
        }
    }
    function dab(px,py,erase){
        const s=dataRow
        const i=Math.floor((px-ox)/dx)-s.bank
        if(i<0 || i>=s.width || py<oy || py>oy+rows*dy)return
        const b=bandAt(i),y=Math.floor((py-oy)/dy)
        if(tool===0){
            const shape=[]
            for(let j=0;j<Math.ceil(s.width/2);j++)shape.push(depthAt(j))
            shape[b]=Math.min(s.depth,Math.max(1,y+1))
            stroke=Object.assign({},s,{depths:shape})
        }else{
            const layer=y-depthAt(b)
            if(layer<0||layer>=s.bedLayers)return
            const paint=Object.assign({},s.paint)
            if(erase||tool===2)delete paint[b*16+layer]
            else paint[b*16+layer]=brush
            stroke=Object.assign({},s,{paint:paint})
        }
    }
    MouseArea {
        id:pointer;objectName:"sectionGrid"
        anchors.fill:parent;enabled:view.editable && !editor.commandBusy
        hoverEnabled:true
        onWheel:e=>{
            if(pressed)return
            const next=Math.max(1,Math.min(16,view.zoom*Math.pow(1.25,e.angleDelta.y/120)))
            const ratio=next/view.zoom
            view.shiftX=(e.x-width/2)*(1-ratio)+view.shiftX*ratio
            view.shiftY=(e.y-height/2)*(1-ratio)+view.shiftY*ratio
            view.zoom=next
            if(next===1)view.fit()
        }
        Rectangle {
            readonly property int col:Math.floor((pointer.mouseX-view.ox)/view.dx)
            readonly property int row:Math.floor((pointer.mouseY-view.oy)/view.dy)
            x:view.ox+col*view.dx;y:view.oy+row*view.dy
            width:view.dx;height:view.dy;color:"#26ffffff";border.color:"#ecf6ff"
            visible:pointer.containsMouse && col>=view.dataRow.bank && col<view.cols-view.dataRow.bank &&
                    row>=0 && row<view.rows
        }
        acceptedButtons:Qt.LeftButton|Qt.RightButton;cursorShape:Qt.CrossCursor
        property point last
        onPressed:m=>{
            if(m.button===Qt.RightButton && view.tool===0){m.accepted=false;return}
            last=Qt.point(m.x,m.y);view.dab(m.x,m.y,m.button===Qt.RightButton)
        }
        onPositionChanged:m=>{
            if(!pressed)return
            const steps=Math.min(256,Math.max(1,Math.ceil(Math.abs(m.x-last.x)/view.dx)))
            for(let j=1;j<=steps;j++)view.dab(last.x+(m.x-last.x)*j/steps,last.y+(m.y-last.y)*j/steps,!!(m.buttons&Qt.RightButton))
            last=Qt.point(m.x,m.y)
        }
        onCanceled:view.stroke=null
        onReleased:{
            const s=view.stroke
            view.stroke=null
            if(s)view.committed({depths:s.depths,paint:s.paint})
        }
    }
}
