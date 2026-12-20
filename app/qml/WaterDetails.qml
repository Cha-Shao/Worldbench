import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Theme.js" as Theme

ColumnLayout {
    id:root
    required property var source
    function edit(changes){ editor.creationEdit("patch",{kind:"waterNodes",id:source.id,changes:changes}) }
    function setPosition(index,value) {
        const pos=source.position.slice()
        pos[index]=value
        const changes={position:pos}
        edit(changes)
    }
    spacing:8
    component NumberRow: RowLayout {
        id:line
        required property string title
        required property string keyName
        required property int current
        required property int lo
        required property int hi
        signal apply(int amount)
        Layout.fillWidth:true
        Label {text:line.title;Layout.fillWidth:true;color:Theme.secondary;elide:Text.ElideRight}
        WorkbenchSpinBox {
            objectName:"water_"+line.keyName
            from:line.lo;to:line.hi;value:line.current;Layout.preferredWidth:118
            onValueModified:if(!scrubbing)line.apply(value)
            onScrubFinished:cancelled=>{if(!cancelled && value!==line.current)line.apply(value)}
        }
    }
    Label {
        visible:root.source.basin && !!root.source.dry
        text:"未形成封闭湖面，请检查洼地位置与水位。"
        Layout.fillWidth:true;wrapMode:Text.WordWrap;color:Theme.warning
    }
    RowLayout {
        Layout.fillWidth:true;spacing:6
        Repeater {
            model:[0,2]
            delegate:RowLayout {
                id:coord
                required property int modelData
                readonly property int current:Math.round(root.source.position[modelData])
                Layout.minimumWidth:0;Layout.fillWidth:true;Layout.preferredWidth:1
                Label {text:coord.modelData?"Z":"X";color:coord.modelData?"#70a9ff":"#e88b8b"}
                WorkbenchSpinBox {
                    objectName:coord.modelData?"water_z":"water_x"
                    Layout.fillWidth:true;Layout.minimumWidth:0;compact:true
                    from:coord.modelData?root.source.minZ:root.source.minX
                    to:coord.modelData?root.source.maxZ:root.source.maxX
                    value:coord.current
                    onValueModified:if(!scrubbing)root.setPosition(coord.modelData,value)
                    onScrubFinished:cancelled=>{if(!cancelled && value!==coord.current)root.setPosition(coord.modelData,value)}
                }
            }
        }
    }
    NumberRow {title:"水位 Y";visible:root.source.basin;keyName:"level";lo:-62;hi:318;current:root.source.level||0;onApply:v=>root.setPosition(1,v)}
    Label {
        visible:root.source.level<editor.seaLevel || (!root.source.basin && root.source.level-root.source.depth < -63)
        text:root.source.level<editor.seaLevel?"水源低于海平面，水面将被海水覆盖至 Y "+editor.seaLevel+"。":"河床已接近世界底部，实际水深会减小。"
        Layout.fillWidth:true;wrapMode:Text.WordWrap;color:Theme.warning
    }
    // Schematic through the node centre, before terrain, graph and brush overrides.
    Canvas {
        id:profile
        objectName:"waterProfile"
        visible:!root.source.basin
        Layout.fillWidth:true;implicitHeight:60
        readonly property var section:root.source
        onSectionChanged:requestPaint()
        onVisibleChanged:if(visible)requestPaint()
        onPaint:{
            const s=section,c=getContext("2d")
            c.reset();c.clearRect(0,0,width,height)
            if(!s.width)return
            const bank=s.bank, cols=s.width+2*bank, dx=width/cols
            const dy=Math.min(14,(height-10)/(s.depth+s.bedLayers))
            const top=height-5-(s.depth+s.bedLayers)*dy
            c.fillStyle="#373b40";c.fillRect(0,top,width,height-top)
            for(let i=0;i<cols;++i){
                const x=Math.round(i*dx), w=Math.round((i+1)*dx)-x
                const r=Math.abs(i+.5-cols/2)
                if(r>=s.width/2){
                    c.fillStyle=s.shore?"#dbb777":"#78946a";c.fillRect(x,top,w,Math.max(2,dy))
                    continue
                }
                const d=Math.max(1,Math.round(s.depth*(1-Math.pow(r*2/s.width,3))))
                c.fillStyle="#277ca5";c.fillRect(x,top,w,d*dy)
                c.fillStyle="#8cdcf2";c.fillRect(x,top,w,Math.min(d*dy,2))
                c.fillStyle=s.side && r>=Math.max(.75,s.width/2-s.sideWidth)?"#a5adb8":"#a47656"
                c.fillRect(x,top+d*dy,w,Math.max(1,s.bedLayers*dy))
            }
        }
        HoverHandler {id:profileHover}
        ToolTip.visible:profileHover.hovered
        ToolTip.delay:350
        ToolTip.text:"截面示意 · 棕色为河底，灰色为独立侧坡，外岸沿用地形时为绿色。实际效果受地形、着色与笔刷影响。"
    }
    NumberRow {visible:!root.source.basin;title:"宽度（格）";keyName:"width";lo:2;hi:256;current:root.source.width||9;onApply:v=>root.edit({width:v})}
    NumberRow {visible:!root.source.basin;title:"开挖深度";keyName:"depth";lo:1;hi:64;current:root.source.depth||3;onApply:v=>root.edit({depth:v})}
    NumberRow {title:root.source.basin?"岸边范围（格）":"外岸宽度（格）";keyName:"bank";lo:0;hi:24;current:root.source.bank??6;onApply:v=>root.edit({bank:v})}
    Rectangle {visible:!root.source.basin;Layout.fillWidth:true;implicitHeight:1;color:Theme.border}
    NumberRow {visible:!root.source.basin;title:"河底厚度（格）";keyName:"bedLayers";lo:1;hi:16;current:root.source.bedLayers||1;onApply:v=>root.edit({bedLayers:v})}
    NumberRow {visible:!root.source.basin;title:"两侧各宽（格）";keyName:"sideWidth";lo:0;hi:32;current:root.source.sideWidth??1;onApply:v=>root.edit({sideWidth:v})}
    Rectangle {Layout.fillWidth:true;implicitHeight:1;color:Theme.border}
    Repeater {
        model:root.source.basin?[["bed","湖底"],["shore","岸边"]]:[["bed","河底"],["side","水下两侧"],["shore","外岸"]]
        delegate:ColumnLayout {
            id:zone
            required property var modelData
            readonly property string key:modelData[0]
            Layout.fillWidth:true
            Label {text:zone.modelData[1]+"材质";font.bold:true}
            ReferencePicker {
                objectName:zone.key==="bed"?"waterBed":zone.key==="side"?"waterSide":"waterShore"
                Layout.fillWidth:true;compact:true;selected:root.source[zone.key]||""
                allowClear:zone.key!=="bed";label:!selected?(zone.key==="side"?"沿用河底材质":"沿用地形材质"):""
                excludedBlocks:["minecraft:water","minecraft:lava","minecraft:cave_air","minecraft:void_air"]
                onChosen:v=>root.edit({[zone.key]:v})
            }
            ReferencePicker {
                visible:zone.key!=="side";objectName:"waterGraph_"+zone.key
                Layout.fillWidth:true;compact:true;kind:"graph";filterKind:"material";allowClear:true
                selected:root.source[zone.key+"Graph"]||""
                label:!selected?"选择地表着色资产（可选）":""
                onChosen:v=>root.edit({[zone.key+"Graph"]:v})
            }
        }
    }
}
