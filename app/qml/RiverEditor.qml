import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Theme.js" as Theme

RowLayout {
    id:root;objectName:"riverEditor"
    required property string assetId
    property var profile:({})
    property int mode:0
    property string brush:"minecraft:stone"
    spacing:0
    function refresh(){profile=assetId?editor.riverProfile(assetId):({})}
    onAssetIdChanged:{refresh();if(grid)grid.fit()}
    Component.onCompleted:refresh()
    Connections {target:editor;function onChanged(){root.refresh()}}
    function patch(changes){
        if(!editor.creationEdit("patch",{kind:"riverProfiles",id:assetId,changes:changes}))refresh()
    }
    function resizeProfile(key,value){
        const s=profile,changes={[key]:value}
        if(key==="width" || key==="depth"){
            const width=changes.width||s.width,depth=changes.depth||s.depth
            if(s.depths.length){
                const shape=[]
                for(let b=0;b<Math.ceil(width/2);b++)
                    shape.push(Math.max(1,Math.round(s.depths[Math.min(s.depths.length-1,Math.floor(b*s.width/width))]*depth/s.depth)))
                changes.depths=shape
            }
        }
        if(key==="width" || key==="bedLayers"){
            const paint={}
            for(const k in s.paint)
                if(Math.floor(k/16)<Math.ceil((changes.width||s.width)/2) && k%16<(changes.bedLayers||s.bedLayers))paint[k]=s.paint[k]
            changes.paint=paint
        }
        patch(changes)
    }
    ColumnLayout {
        Layout.fillWidth:true;Layout.fillHeight:true;Layout.minimumWidth:260;spacing:0
        RowLayout {
            Layout.fillWidth:true;Layout.margins:12;spacing:6
            Repeater {
                model:[["tool0",qsTr("塑形"),qsTr("拖动设置水深，左右同步")],["tool4",qsTr("涂绘"),qsTr("在河床格上绘制材质，右键清除")],["trash",qsTr("擦除"),qsTr("擦除单格涂绘，恢复分区材质")]]
                delegate:WorkbenchButton {
                    required property int index
                    required property var modelData
                    objectName:"riverTool"+index
                    checked:root.mode===index
                    contentItem:RowLayout {
                        WorkbenchGlyph {kind:modelData[0];ink:Theme.text}
                        Label {text:modelData[1]}
                    }
                    ToolTip.visible:hovered;ToolTip.text:modelData[2]
                    onClicked:root.mode=index
                }
            }
            Item {Layout.fillWidth:true}
            WorkbenchButton {text:qsTr("恢复曲线");enabled:!!root.profile.depths?.length;onClicked:root.patch({depths:[]})}
            WorkbenchButton {text:qsTr("清除涂绘");enabled:Object.keys(root.profile.paint||{}).length>0;onClicked:root.patch({paint:{}})}
        }
        Rectangle {
            Layout.fillWidth:true;Layout.fillHeight:true;color:Theme.field;clip:true
            RiverSection {
                id:grid;anchors.fill:parent;anchors.margins:24
                section:root.profile;editable:true;tool:root.mode;brush:root.brush
                onCommitted:changes=>root.patch(changes)
            }
        }
        RowLayout {
            Layout.fillWidth:true;Layout.margins:12
            Label {text:qsTr("左右镜像");color:Theme.secondary}
            WorkbenchButton {
                text:Math.round(grid.zoom*100)+"%";flat:true;onClicked:grid.fit()
                ToolTip.visible:hovered;ToolTip.text:qsTr("滚轮缩放，点击恢复全图")
            }
            Item {Layout.fillWidth:true}
            Label {text:qsTr("河宽 ")+(root.profile.width||0)+qsTr(" 格    最大深度 ")+(root.profile.depth||0)+qsTr(" 格");color:Theme.secondary}
        }
    }
    Rectangle {Layout.fillHeight:true;implicitWidth:1;color:Theme.divider}
    WorkbenchScrollView {
        id:side;Layout.preferredWidth:292;Layout.fillHeight:true;contentWidth:availableWidth;clip:true
        ColumnLayout {
            width:side.availableWidth-26;x:12;spacing:9
            PanelHeading {
                title:qsTr("河道截面"); glyph:"river"
                hint:qsTr("拖动曲线调整水深，左右同步。涂绘模式下在河床格上指定材质，右键清除。滚轮缩放，点击缩放百分比恢复全图。")
            }
            WorkbenchTextField {
                Layout.fillWidth:true;text:root.profile.name||"";maximumLength:128
                onEditingFinished:if(text!==root.profile.name&&!editor.renameLibraryAsset(root.assetId,text))text=root.profile.name
            }
            Repeater {
                model:[["width",qsTr("河宽"),2,256],["depth",qsTr("最大深度"),1,64],["bedLayers",qsTr("河底厚度"),1,16],["sideWidth",qsTr("两侧各宽"),0,32],["bank",qsTr("外岸宽度"),0,24]]
                delegate:RowLayout {
                    required property var modelData
                    Label {text:modelData[1];Layout.fillWidth:true;color:Theme.secondary}
                    WorkbenchSpinBox {
                        objectName:"profile_"+modelData[0];Layout.preferredWidth:118
                        from:modelData[2];to:modelData[3];value:root.profile[modelData[0]]??from
                        onValueModified:if(!scrubbing)root.resizeProfile(modelData[0],value)
                        onScrubFinished:cancelled=>{if(!cancelled)root.resizeProfile(modelData[0],value)}
                    }
                }
            }
            Rectangle {Layout.fillWidth:true;implicitHeight:1;color:Theme.border}
            Repeater {
                model:[["brush",qsTr("涂绘方块")],["bed",qsTr("河底")],["side",qsTr("水下两侧")],["shore",qsTr("外岸")]]
                delegate:ColumnLayout {
                    required property var modelData
                    readonly property string field:modelData[0]
                    Layout.fillWidth:true;spacing:4
                    Label {text:modelData[1];color:field==="brush"?Theme.accent:Theme.text}
                    ReferencePicker {
                        objectName:"profileMaterial_"+field;Layout.fillWidth:true
                        selected:field==="brush"?root.brush:root.profile[field]||""
                        allowClear:field==="side"||field==="shore"
                        label:selected?"":field==="side"?qsTr("沿用河底"):qsTr("沿用地形")
                        excludedBlocks:["minecraft:water","minecraft:lava","minecraft:cave_air","minecraft:void_air"]
                        onChosen:v=>{if(field==="brush"){root.brush=v;root.mode=1}else root.patch({[field]:v})}
                    }
                }
            }
            Item {implicitHeight:12}
        }
    }
}
