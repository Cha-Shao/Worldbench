import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Theme.js" as Theme

ColumnLayout {
    id:root
    objectName:"roadDetails"
    required property var source
    readonly property bool group:source.kind==="roadNetworks"
    readonly property bool connected:!!source.systemId
    readonly property var style:source.style||({})
    readonly property var choices:style.assets||[]
    readonly property var coordinates:source.position||[0,0,0]
    readonly property var modes:["normal","intersect","difference"]
    property int epoch:0
    spacing:8
    function apply(op,changes) {
        if (!source.id || editor.commandBusy)return
        if (!editor.creationEdit(op,{id:source.id,kind:source.kind,changes:changes}))epoch++
    }
    function settings(changes){apply("roadSettings",changes)}
    function setPosition(axis,value){
        const p=coordinates.slice()
        if (p[axis]===value)return
        p[axis]=value
        apply("patch",axis===1?{position:p,followTerrain:false}:{position:p})
    }
    function replaceChoice(i,fields) {
        const rows=choices.slice()
        if(i>=rows.length)return
        if(fields)rows[i]=Object.assign({},rows[i],fields)
        else rows.splice(i,1)
        settings({assets:rows})
    }
    ColumnLayout {
        visible:!root.group
        Layout.fillWidth:true
        Label {text:qsTr("节点位置");color:Theme.secondary}
        RowLayout {
            Layout.fillWidth:true
            Repeater {
                model:3
                delegate:ColumnLayout {
                    required property int index
                    id:coord
                    Layout.fillWidth:true;Layout.minimumWidth:0;Layout.preferredWidth:1
                    Label {text:["X","Y","Z"][coord.index];color:["#e88b8b","#9bd497","#70a9ff"][coord.index]}
                    WorkbenchSpinBox {
                        objectName:"roadPosition"+coord.index
                        compact:true;Layout.fillWidth:true;Layout.minimumWidth:0
                        from:root.source["min"+["X","Y","Z"][coord.index]]??-100000
                        to:root.source["max"+["X","Y","Z"][coord.index]]??100000
                        value:{root.epoch;return root.coordinates[coord.index]}
                        onValueModified:if(!scrubbing)root.setPosition(coord.index,value)
                        onScrubFinished:cancelled=>{if(!cancelled)root.setPosition(coord.index,value);else root.epoch++}
                    }
                }
            }
        }
        WorkbenchCheckBox {
            objectName:"roadFollowTerrain"
            text:qsTr("跟随地形高度")
            checked:{root.epoch;return root.source.followTerrain??true}
            onToggled:root.apply("patch",{position:root.coordinates,followTerrain:checked})
        }
        RowLayout {
            Layout.fillWidth:true;visible:root.connected
            WorkbenchCheckBox {
                objectName:"roadIndividual"
                text:qsTr("单独调整")
                checked:{root.epoch;return !!root.source.individual}
                onToggled:root.settings({individual:checked})
            }
            Item {Layout.fillWidth:true}
            WorkbenchButton {
                objectName:"selectRoadNetwork"
                text:qsTr("选择路网")
                onClicked:editor.selectedNode=root.source.systemId
            }
        }
    }
    Label {
        visible:!root.group && root.connected && !root.source.individual
        text:qsTr("以下设置将应用到整个路网。")
        Layout.fillWidth:true;wrapMode:Text.Wrap;color:Theme.secondary
    }
    Rectangle {Layout.fillWidth:true;implicitHeight:1;color:Theme.border}
    RowLayout {
        Layout.fillWidth:true
        Label {text:qsTr("结构资产");font.bold:true;Layout.fillWidth:true}
        WorkbenchButton {
            objectName:"addRoadAsset";text:"＋";implicitWidth:32
            enabled:root.choices.length<64
            Accessible.name:qsTr("添加结构")
            ToolTip.visible:hovered;ToolTip.text:Accessible.name;ToolTip.delay:350
            onClicked:root.settings({assets:root.choices.concat([{assetId:"",weight:1}])})
        }
    }
    Label {
        visible:!root.choices.length
        text:qsTr("点击 ＋ 添加结构。多个结构按权重随机放置。")
        Layout.fillWidth:true;wrapMode:Text.Wrap;color:Theme.secondary
    }
    Repeater {
        model:root.choices.length
        delegate:ColumnLayout {
            id:entry
            required property int index
            readonly property var choice:root.choices[index]||({})
            Layout.fillWidth:true;spacing:3
            ReferencePicker {
                objectName:"roadAsset"+entry.index
                kind:"structure";selected:entry.choice.assetId||""
                Layout.fillWidth:true;Layout.minimumWidth:0
                onChosen:id=>root.replaceChoice(entry.index,{assetId:id})
            }
            RowLayout {
                Layout.fillWidth:true
                Label {text:qsTr("权重");Layout.fillWidth:true;color:Theme.secondary}
                WorkbenchSpinBox {
                    objectName:"roadWeight"+entry.index
                    from:0;to:100000000;stepSize:100;dragStep:10
                    value:{root.epoch;return Math.round((entry.choice.weight??1)*100)}
                    textFromValue:v=>String(v/100)
                    valueFromText:t=>Math.round(Number(t)*100)
                    Layout.preferredWidth:115
                    onValueModified:if(!scrubbing)root.replaceChoice(entry.index,{weight:value/100})
                    onScrubFinished:cancelled=>{if(!cancelled)root.replaceChoice(entry.index,{weight:value/100});else root.epoch++}
                }
                WorkbenchButton {
                    objectName:"removeRoadAsset"+entry.index
                    text:"−";implicitWidth:32
                    Accessible.name:qsTr("移除结构引用")
                    ToolTip.visible:hovered;ToolTip.text:Accessible.name;ToolTip.delay:350
                    onClicked:root.replaceChoice(entry.index,null)
                }
            }
        }
    }
    RowLayout {
        Layout.fillWidth:true
        Label {text:qsTr("采样密度");Layout.fillWidth:true}
        WorkbenchSpinBox {
            objectName:"roadDensity"
            from:1;to:1000;stepSize:10;dragStep:1
            value:{root.epoch;return Math.round((root.style.density??1)*1000)}
            textFromValue:v=>String(v/1000)
            valueFromText:t=>Math.round(Number(t)*1000)
            Layout.preferredWidth:115
            onValueModified:if(!scrubbing)root.settings({density:value/1000})
            onScrubFinished:cancelled=>{if(!cancelled)root.settings({density:value/1000});else root.epoch++}
        }
    }
    Label {
        text:qsTr("约每 %1 格放置一次").arg(Number((1/(root.style.density||1)).toFixed(2)))
        Layout.fillWidth:true;wrapMode:Text.Wrap;color:Theme.muted
    }
    RowLayout {
        Layout.fillWidth:true
        Label {text:qsTr("弯曲度 %");Layout.fillWidth:true}
        WorkbenchSpinBox {
            objectName:"roadBend"
            from:0;to:100
            value:{root.epoch;return Math.round(root.style.bend??0)}
            Layout.preferredWidth:115
            onValueModified:if(!scrubbing)root.settings({bend:value})
            onScrubFinished:cancelled=>{if(!cancelled)root.settings({bend:value});else root.epoch++}
        }
    }
    RowLayout {
        Layout.fillWidth:true
        Label {text:qsTr("随机种子");Layout.fillWidth:true}
        WorkbenchSpinBox {
            objectName:"roadSeed"
            from:-2147483647;to:2147483647
            value:{root.epoch;return root.style.seed??1}
            Layout.preferredWidth:145
            onValueModified:if(!scrubbing)root.settings({seed:value})
            onScrubFinished:cancelled=>{if(!cancelled)root.settings({seed:value});else root.epoch++}
        }
    }
    RowLayout {
        Layout.fillWidth:true
        Label {text:qsTr("宽度溢出");Layout.fillWidth:true}
        WorkbenchSpinBox {
            objectName:"roadWidthOverflow"
            from:0;to:32
            value:{root.epoch;return root.style.widthOverflow??4}
            Layout.preferredWidth:115
            onValueModified:if(!scrubbing)root.settings({widthOverflow:value})
            onScrubFinished:cancelled=>{if(!cancelled)root.settings({widthOverflow:value});else root.epoch++}
        }
    }
    Label {
        text:qsTr("向外平滑抬升 %1 格地形，结构宽度不变。").arg(root.style.widthOverflow??4)
        Layout.fillWidth:true;wrapMode:Text.Wrap;color:Theme.muted
    }
    RowLayout {
        Layout.fillWidth:true
        Label {text:qsTr("地形混合");Layout.fillWidth:true}
        WorkbenchComboBox {
            objectName:"roadBlend"
            Layout.preferredWidth:115
            model:[qsTr("常规"),qsTr("相交"),qsTr("差值")]
            currentIndex:{root.epoch;return Math.max(0,root.modes.indexOf(root.style.blend))}
            onActivated:index=>root.settings({blend:root.modes[index]})
        }
    }
    Label {
        text:root.style.blend==="intersect"?qsTr("只保留结构和地形重叠的部分。"):
             root.style.blend==="difference"?qsTr("从地形中挖除与结构重叠的部分。"):qsTr("沿路径放置完整结构。")
        Layout.fillWidth:true;wrapMode:Text.Wrap;color:Theme.secondary
    }
}
