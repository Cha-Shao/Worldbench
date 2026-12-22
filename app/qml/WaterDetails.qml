import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Theme.js" as Theme

ColumnLayout {
    id:root
    required property var source
    readonly property bool group:source.kind==="waterSystems"
    readonly property bool excludeSea:!!source.excludeSea
    readonly property var fluid: source.fluid||({})
    function applyFluid(values){return editor.creationEdit("fluid",{id:source.id,changes:values})}
    property bool lakes:false
    readonly property bool basin:group?(!source.river || lakes && !!source.lake):!!source.basin
    readonly property var style:group?(basin?source.lake:source.river)||{}:source
    readonly property var profile:style.useProfile && style.profileId ? getProfile(style.profileId):({})
    function getProfile(id){editor.libraryAssets;return editor.riverProfile(id)}
    function edit(changes){return editor.creationEdit("waterStyle",{id:source.id,basin:basin,changes:changes})}
    onGroupChanged:if(!group)lakes=false
    function setPosition(index,value) {
        const pos=source.position.slice()
        pos[index]=value
        const changes={position:pos}
        editor.creationEdit("patch",{kind:"waterNodes",id:source.id,changes:changes})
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
        visible:!root.group && root.source.basin && !!root.source.dry
        text:qsTr("未形成封闭湖面，请检查洼地位置与水位。")
        Layout.fillWidth:true;wrapMode:Text.WordWrap;color:Theme.warning
    }
    RowLayout {
        visible:!root.group;Layout.fillWidth:true;spacing:6
        Repeater {
            model:root.group?[]:[0,2]
            delegate:RowLayout {
                id:coord
                required property int modelData
                readonly property int current:Math.round(root.source.position?.[modelData]??0)
                Layout.minimumWidth:0;Layout.fillWidth:true;Layout.preferredWidth:1
                Label {text:coord.modelData?"Z":"X";color:coord.modelData?"#70a9ff":"#e88b8b"}
                WorkbenchSpinBox {
                    objectName:coord.modelData?"water_z":"water_x"
                    Layout.fillWidth:true;Layout.minimumWidth:0;compact:true
                    from:(coord.modelData?root.source.minZ:root.source.minX)??0
                    to:(coord.modelData?root.source.maxZ:root.source.maxX)??0
                    value:coord.current
                    onValueModified:if(!scrubbing)root.setPosition(coord.modelData,value)
                    onScrubFinished:cancelled=>{if(!cancelled && value!==coord.current)root.setPosition(coord.modelData,value)}
                }
            }
        }
    }
    Label {
        visible:root.excludeSea
        text:!root.source.enabled?qsTr("实例已隐藏。"):root.source.seaExcluded?
            qsTr("已排除封闭盆地内的自动海水，保留河道、湖泊和显式水方块。"):
            qsTr("请移至海平面以下的盆地。地形与地图边缘相通时不排水。")
        Layout.fillWidth:true;wrapMode:Text.WordWrap
        color:root.source.enabled && !root.source.seaExcluded?Theme.warning:Theme.secondary
    }
    RowLayout {
        visible:!root.excludeSea
        Label {text:qsTr("整个水系");color:Theme.secondary;Layout.fillWidth:true}
        WorkbenchComboBox {
            objectName:"waterFluid";model:[qsTr("水"),qsTr("岩浆")];Layout.preferredWidth:118
            currentIndex:root.fluid.kind==="lava"?1:0
            onActivated:root.applyFluid({kind:currentIndex?"lava":"water"})
        }
    }
    ColumnLayout {
        visible:root.fluid.kind==="lava" && !root.excludeSea
        Layout.fillWidth:true
        Repeater {
            model:[["speed",qsTr("流速 %"),1,400,100],["viscosity",qsTr("黏度 %"),0,100,40],
                   ["cooling",qsTr("冷却距离 · 0 关闭"),0,32768,0],["crust",qsTr("结壳 %"),0,100,0],
                   ["accretion",qsTr("堆积厚度"),0,16,0],["glow",qsTr("邻块暖光 %"),0,100,100]]
            delegate:NumberRow {
                required property var modelData
                title:modelData[1];keyName:modelData[0];lo:modelData[2];hi:modelData[3]
                current:root.fluid[keyName]??modelData[4]
                onApply:v=>{const args={};args[keyName]=v;root.applyFluid(args)}
            }
        }
        WorkbenchComboBox {
            Layout.fillWidth:true;model:[qsTr("保留水与岩浆边界"),qsTr("交界生成黑曜石"),qsTr("交界生成圆石")]
            currentIndex:root.fluid.contact||0
            onActivated:root.applyFluid({contact:currentIndex})
        }
    }
    NumberRow {title:qsTr("水位 Y");visible:!root.group && root.source.basin;keyName:"level";lo:-62;hi:318;current:root.source.level||0;onApply:v=>root.setPosition(1,v)}
    Label {
        visible:!root.group && !root.excludeSea && root.fluid.kind!=="lava" && ((!root.source.seaExcluded && root.source.level<editor.seaLevel) || (!root.source.basin && root.source.level-root.style.depth < -63))
        text:!root.source.seaExcluded && root.source.level<editor.seaLevel?qsTr("水源低于海平面，水面将被海水覆盖至 Y ")+editor.seaLevel+"。":qsTr("河床已接近世界底部，实际水深会减小。")
        Layout.fillWidth:true;wrapMode:Text.WordWrap;color:Theme.warning
    }
    RowLayout {
        visible:!root.group && !root.excludeSea;Layout.fillWidth:true
        WorkbenchCheckBox {
            objectName:"waterIndividual";text:qsTr("单独调整");Layout.fillWidth:true
            checked:!!root.source.individual
            onToggled:root.edit({individual:checked})
            ToolTip.visible:hovered
            ToolTip.text:qsTr("关闭后沿用水系设置，重新开启恢复本节点上次的设置")
        }
        WorkbenchButton {
            text:qsTr("水系设置");objectName:"waterParent"
            onClicked:{
                root.lakes=root.basin
                editor.selectedNode=root.source.systemId
            }
        }
    }
    RowLayout {
        visible:root.group && !!root.source.lake && !!root.source.river
        Layout.fillWidth:true
        WorkbenchButton {objectName:"waterRiverTab";text:qsTr("河道");checked:!root.basin;Layout.fillWidth:true;onClicked:root.lakes=false}
        WorkbenchButton {objectName:"waterLakeTab";text:qsTr("湖泊");checked:root.basin;Layout.fillWidth:true;onClicked:root.lakes=true}
    }
    ColumnLayout {
        visible:!root.excludeSea && (root.group || !!root.source.individual)
        Layout.fillWidth:true;spacing:8
        RowLayout {
            visible:!root.basin;Layout.fillWidth:true
            WorkbenchButton {
                objectName:"waterPcgMode";text:qsTr("PCG 着色");checked:!root.style.useProfile;Layout.fillWidth:true
                onClicked:if(!checked)root.edit({useProfile:false})
            }
            WorkbenchButton {
                objectName:"waterProfileMode";text:qsTr("截面资产");checked:!!root.style.useProfile;Layout.fillWidth:true
                onClicked:if(!checked)root.edit({useProfile:true})
            }
        }
        ReferencePicker {
            visible:!root.basin && !!root.style.useProfile
            objectName:"waterProfileRef";kind:"riverProfile";Layout.fillWidth:true;allowClear:true
            selected:root.style.profileId||"";label:selected?"":qsTr("选择河道截面")
            onChosen:id=>root.edit({profileId:id})
        }
        RowLayout {
            Layout.fillWidth:true;visible:!root.basin && !!root.style.useProfile
            WorkbenchButton {
                Layout.fillWidth:true;text:qsTr("新建截面");objectName:"createFromWater"
                onClicked:{
                    const id=editor.createRiverProfile("",root.style)
                    if(id && root.edit({profileId:id}))root.Window.window.openAsset(id)
                }
            }
            WorkbenchButton {
                Layout.fillWidth:true;text:qsTr("编辑截面");enabled:!!root.profile.id
                onClicked:root.Window.window.openAsset(root.profile.id)
            }
        }
        NumberRow {visible:!root.style.basin&&!root.style.useProfile;title:qsTr("宽度（格）");keyName:"width";lo:2;hi:256;current:root.style.width||9;onApply:v=>root.edit({width:v})}
        NumberRow {visible:!root.style.basin&&!root.style.useProfile;title:qsTr("开挖深度");keyName:"depth";lo:1;hi:64;current:root.style.depth||3;onApply:v=>root.edit({depth:v})}
        NumberRow {visible:!root.style.useProfile;title:root.style.basin?qsTr("岸边范围（格）"):qsTr("外岸宽度（格）");keyName:"bank";lo:0;hi:24;current:root.style.bank??6;onApply:v=>root.edit({bank:v})}
        Rectangle {visible:!root.style.basin&&!root.style.useProfile;Layout.fillWidth:true;implicitHeight:1;color:Theme.border}
        NumberRow {visible:!root.style.basin&&!root.style.useProfile;title:qsTr("河底厚度（格）");keyName:"bedLayers";lo:1;hi:16;current:root.style.bedLayers||1;onApply:v=>root.edit({bedLayers:v})}
        NumberRow {visible:!root.style.basin&&!root.style.useProfile;title:qsTr("两侧各宽（格）");keyName:"sideWidth";lo:0;hi:32;current:root.style.sideWidth??1;onApply:v=>root.edit({sideWidth:v})}
        Rectangle {Layout.fillWidth:true;implicitHeight:1;color:Theme.border}
        RiverSection {
            visible:!root.basin && (!root.style.useProfile || !!root.profile.id);objectName:"waterProfile";Layout.fillWidth:true;Layout.preferredHeight:72
            section:root.profile.id?root.profile:root.style
        }
        Repeater {
            // A picker can publish new details while its popup is still handling a click.
            // Keep its delegate alive across style updates and library loads.
            model:["bed","side","shore"]
            delegate:ColumnLayout {
                id:zone
                required property var modelData
                readonly property string key:modelData
                visible:!root.style.useProfile && (!root.basin || key!=="side")
                Layout.fillWidth:true
                RowLayout {
                    Layout.fillWidth:true
                    Rectangle {implicitWidth:9;implicitHeight:9;radius:2;color:zone.key==="bed"?"#ae805d":zone.key==="side"?"#a5adb8":"#dbb777"}
                    Label {
                        readonly property string title:zone.key==="bed"?(root.basin?qsTr("湖底"):qsTr("河底")):zone.key==="side"?qsTr("水下两侧"):root.basin?qsTr("湖岸"):qsTr("外岸")
                        text:title+(root.style[zone.key+"Graph"]?" · PCG":"")
                        font.bold:true;Layout.fillWidth:true;elide:Text.ElideRight
                    }
                    ReferencePicker {
                        objectName:zone.key==="bed"?"waterBed":zone.key==="side"?"waterSide":"waterShore"
                        Layout.preferredWidth:155;Layout.minimumWidth:80;compact:true;selected:root.style[zone.key]||""
                        allowClear:zone.key!=="bed";label:!selected?(zone.key==="side"?qsTr("沿用河底材质"):qsTr("沿用地形材质")):""
                        excludedBlocks:["minecraft:water","minecraft:lava","minecraft:cave_air","minecraft:void_air"]
                        onChosen:v=>root.edit({[zone.key]:v})
                    }
                }
                ReferencePicker {
                    visible:zone.key!=="side";objectName:"waterGraph_"+zone.key
                    Layout.fillWidth:true;compact:true;kind:"graph";filterKind:"material";allowClear:true
                    selected:root.style[zone.key+"Graph"]||""
                    label:!selected?(root.basin?(zone.key==="bed"?qsTr("选择湖底 PCG 着色"):qsTr("选择湖岸 PCG 着色")):qsTr("选择地表着色资产（可选）")):""
                    onChosen:v=>root.edit({[zone.key+"Graph"]:v})
                }
            }
        }
    }
}
