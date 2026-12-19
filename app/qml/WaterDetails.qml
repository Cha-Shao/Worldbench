import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Theme.js" as Theme

ColumnLayout {
    id:root
    required property var source
    property var nodes:editor.waterNodes
    readonly property var edges:editor.waterEdges.filter(e=>e.from===source.id||e.to===source.id)
    readonly property var choices:nodes.filter(n=>n.enabled && n.id!==source.id && !edges.some(e=>e.from===n.id||e.to===n.id))
    function edit(changes){ editor.creationEdit("patch",{kind:"waterNodes",id:source.id,changes:changes}) }
    function setPosition(index,value) {
        const pos=source.position.slice()
        pos[index]=value
        const changes={position:pos}
        if(index===1)changes.followGround=false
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
        text:root.source.basin?(root.source.dry?"当前水位没有形成封闭湖面。请检查水位是否高于湖底、低于溢出口，并将节点移入洼地。":"湖面沿连通的洼地展开，调整水位可改变岸线。"):"点击地表放置水源，从 ＋ 拖到另一水源开挖河道。按住 Shift 连线指定瀑布。"
        Layout.fillWidth:true;wrapMode:Text.WordWrap;color:Theme.secondary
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
    RowLayout {
        visible:!root.source.basin
        WorkbenchCheckBox {
            text:"水位随地形";objectName:"waterFollow";checked:root.source.followGround
            onToggled:if(checked)root.edit({followGround:true});else root.setPosition(1,root.source.level)
        }
        Item{Layout.fillWidth:true}
        Label {text:"Y  "+root.source.level;color:"#88cdf2"}
    }
    NumberRow {title:"水位 Y";visible:!root.source.followGround;keyName:"level";lo:-62;hi:318;current:root.source.level||0;onApply:v=>root.setPosition(1,v)}
    Label {
        visible:root.source.level<editor.seaLevel || root.source.level-root.source.depth < -63
        text:root.source.level<editor.seaLevel?"水源低于海平面，水面将被海水覆盖至 Y "+editor.seaLevel+"。":"河床已接近世界底部，实际水深会减小。"
        Layout.fillWidth:true;wrapMode:Text.WordWrap;color:Theme.warning
    }
    NumberRow {visible:!root.source.basin;title:"宽度（格）";keyName:"width";lo:2;hi:256;current:root.source.width||9;onApply:v=>root.edit({width:v})}
    NumberRow {visible:!root.source.basin;title:"中心水深";keyName:"depth";lo:1;hi:64;current:root.source.depth||3;onApply:v=>root.edit({depth:v})}
    NumberRow {title:root.source.basin?"岸边范围（格）":"岸坡过渡（格）";keyName:"bank";lo:0;hi:24;current:root.source.bank??6;onApply:v=>root.edit({bank:v})}
    WorkbenchCheckBox {
        text:"按洼地填水";checked:!!root.source.basin
        onToggled:root.edit({basin:checked,followGround:false,position:[root.source.position[0],root.source.level,root.source.position[2]]})
    }
    Rectangle {Layout.fillWidth:true;implicitHeight:1;color:Theme.border}
    Label {text:"相连水道  "+root.edges.length;font.bold:true}
    RowLayout {
        Layout.fillWidth:true;visible:root.choices.length>0
        SceneNodePicker {
            id:target;objectName:"waterTarget";Layout.fillWidth:true;Layout.minimumWidth:0
            nodes:root.choices;nodeKind:"water"
        }
        WorkbenchButton {
            objectName:"linkWater";implicitWidth:32;enabled:!!target.currentValue
            ToolTip.visible:hovered;ToolTip.text:"连接到所选水源";Accessible.name:ToolTip.text
            contentItem:Item{WorkbenchGlyph{anchors.centerIn:parent;kind:"link"}}
            onClicked:editor.connectWater(root.source.id,target.currentValue,"auto")
        }
    }
    Repeater {
        model:root.edges
        delegate:ColumnLayout {
            id:link
            required property var modelData
            readonly property var other:root.nodes.find(n=>n.id===(modelData.from===root.source.id?modelData.to:modelData.from))
            readonly property int drop:Math.abs((other?.level||0)-root.source.level)
            function update(changes){editor.creationEdit("patch",{kind:"waterEdges",id:modelData.id,changes:changes})}
            Layout.fillWidth:true
            RowLayout {
                Layout.fillWidth:true
                Label {Layout.fillWidth:true;elide:Text.ElideRight;text:(link.drop?(root.source.level>link.other?.level?"流向 ":"来自 "):"连通 ")+(link.other?.name||"")+"   ·   落差 "+link.drop+" 格";color:Theme.secondary}
                WorkbenchButton {
                    objectName:"splitWater_"+link.modelData.id
                    implicitWidth:30;flat:true;ToolTip.visible:hovered;ToolTip.text:"沿河道插入控制点，拖动调整弯曲";Accessible.name:ToolTip.text
                    text:"＋";font.pixelSize:16
                    onClicked:editor.creationEdit("splitWater",{id:link.modelData.id})
                }
                WorkbenchButton {
                    implicitWidth:28;flat:true;ToolTip.visible:hovered;ToolTip.text:"断开水道";Accessible.name:ToolTip.text
                    contentItem:Item{WorkbenchGlyph{anchors.centerIn:parent;kind:"trash"}}
                    onClicked:editor.creationEdit("remove",{kind:"waterEdges",id:link.modelData.id})
                }
            }
            RowLayout {
                Layout.fillWidth:true
                Repeater {
                    model:[["auto","自动","water"],["river","河流","river"],["falls","瀑布","falls"]]
                    delegate:WorkbenchButton {
                        id:mode
                        required property var modelData
                        objectName:"waterMode_"+modelData[0]
                        checked:link.modelData.mode===modelData[0];Layout.fillWidth:true
                        enabled:modelData[0]!=="falls"||link.drop>0
                        Accessible.name:modelData[1]
                        contentItem:RowLayout {
                            spacing:4
                            WorkbenchGlyph{kind:mode.modelData[2];ink:"#8acde5"}
                            Label{text:mode.modelData[1];color:mode.enabled?Theme.text:Theme.muted}
                        }
                        onClicked:link.update({mode:modelData[0]})
                    }
                }
            }
            NumberRow {title:"顺应地形 %";keyName:"meander";lo:0;hi:100;current:link.modelData.meander;onApply:v=>link.update({meander:v})}
            NumberRow {title:"落差位置 %";keyName:"fallAt";visible:link.modelData.mode==="falls";lo:5;hi:95;current:link.modelData.fallAt;onApply:v=>link.update({fallAt:v})}
            Label {
                text:!link.drop?"两端等高。调整水位后可以形成瀑布。":link.modelData.mode==="falls"?"拖动水面上的瀑布图标调整位置，从上游起算。":link.modelData.mode==="river"?"水位从上游逐步下降。":"自动模式会在陡崖形成瀑布。"
                Layout.fillWidth:true;wrapMode:Text.WordWrap;color:Theme.muted;font.pixelSize:11
            }
        }
    }
    Rectangle {Layout.fillWidth:true;implicitHeight:1;color:Theme.border}
    Repeater {
        model:[["bed","底部"],["shore","岸边"]]
        delegate:ColumnLayout {
            id:zone
            required property var modelData
            readonly property string key:modelData[0]
            Layout.fillWidth:true
            Label {text:zone.modelData[1]+"材质";font.bold:true}
            ReferencePicker {
                objectName:zone.key==="bed"?"waterBed":"waterShore"
                Layout.fillWidth:true;selected:root.source[zone.key]||""
                allowClear:zone.key==="shore";label:!selected?"沿用地形材质":""
                excludedBlocks:["minecraft:water","minecraft:lava","minecraft:cave_air","minecraft:void_air"]
                onChosen:v=>root.edit({[zone.key]:v})
            }
            ReferencePicker {
                objectName:"waterGraph_"+zone.key
                Layout.fillWidth:true;kind:"graph";filterKind:"material";allowClear:true
                selected:root.source[zone.key+"Graph"]||""
                label:!selected?"选择地表着色资产（可选）":""
                onChosen:v=>root.edit({[zone.key+"Graph"]:v})
            }
        }
    }
    Label {text:"着色图未覆盖的位置使用上方方块。";color:Theme.muted;Layout.fillWidth:true;wrapMode:Text.Wrap}
}
