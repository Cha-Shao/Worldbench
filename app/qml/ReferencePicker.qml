import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Theme.js" as Theme

Item {
    id: root
    property string kind:"block"
    property string selected:""
    property string excludeId:""
    property bool allowClear:false
    property var options:null
    property string version:""
    property bool allowManual:true
    property string label:""
    readonly property bool material:kind==="block"
    readonly property string key:material?selected.split("[")[0]:selected
    property var swatch:({})
    readonly property var entries:material?[]:options||editor.libraryAssets.filter(a=>
        a.id!==excludeId && (kind==="graph"?a.collection==="graphs":a.collection==="assets"))
    readonly property var active:material?swatch:(entries.find(a=>a.id===key)||{})
    readonly property string caption:label||active.title||active.name||selected||
        (material?"选择材质":kind==="graph"?"选择子图":"选择结构")
    signal chosen(string value)
    implicitHeight:48
    implicitWidth:215
    function updateSwatch(){
        swatch=material && key?(editor.blockCatalog(key).find(a=>a.name===key)||{}):({})
    }
    onKeyChanged:updateSwatch()
    onMaterialChanged:updateSwatch()
    Component.onCompleted:updateSwatch()
    Connections {target:editor;function onCatalogChanged(){root.updateSwatch();if(popup.visible)popup.load()}}
    function pick(value) {
        if(!material && !options && value && !editor.prepareLibraryAsset(value))return
        popup.close()
        chosen(value)
    }
    Button {
        id:button;objectName:root.objectName+"Button"
        anchors.fill:parent;hoverEnabled:true;padding:5
        Accessible.name:root.caption
        background:Rectangle {color:button.hovered?Theme.hover:Theme.field;radius:3;border.color:popup.visible?Theme.accent:Theme.border}
        contentItem:RowLayout {
            spacing:8
            ReferenceThumb {objectName:root.objectName+"Thumb";version:root.version;entry:root.active;material:root.material;Layout.preferredWidth:36;Layout.preferredHeight:36}
            ColumnLayout {
                spacing:1;Layout.fillWidth:true
                Label {text:root.caption;Layout.fillWidth:true;color:Theme.text;elide:Text.ElideRight}
                Label {text:root.active.folder||root.selected||"点击搜索";elide:Text.ElideMiddle;color:Theme.muted;font.pixelSize:10;Layout.fillWidth:true}
            }
            Label {text:"▾";color:Theme.secondary;Layout.rightMargin:3}
        }
        onClicked:{
            const p=button.mapToItem(popup.parent,0,0)
            popup.x=Math.max(6,Math.min(p.x,popup.parent.width-popup.width-6))
            popup.y=Math.max(6,Math.min(p.y+height+3,popup.parent.height-popup.height-6))
            query.text=""
            state.text=root.selected
            popup.open()
        }
    }
    Popup {
        id:popup;objectName:root.objectName+"Popup"
        parent:Overlay.overlay;focus:true;padding:8
        width:Math.min(364,parent?parent.width-12:364)
        height:Math.min(430,parent?parent.height-12:430)
        background:Rectangle {radius:4;color:Theme.panel;border.color:Theme.border}
        function load(){
            const term=query.text.trim().toLowerCase()
            results.model=root.material ? editor.blockCatalog(term).filter(m=>m.name!=="minecraft:air")
                :root.entries.filter(a=>(a.name+" "+a.id+" "+a.folder).toLowerCase().includes(term))
            results.currentIndex=results.count?0:-1
            results.positionViewAtBeginning()
        }
        onOpened:{load();query.forceActiveFocus()}
        onClosed:{delay.stop();results.model=[]}
        Timer {id:delay;interval:105;onTriggered:if(popup.visible)popup.load()}
        contentItem:ColumnLayout {
            spacing:6
            WorkbenchTextField {
                id:query;objectName:root.objectName+"Search";Layout.fillWidth:true
                placeholderText:root.material?"搜索中文、拼音、首字母或方块 ID":"搜索名称、目录或 ID"
                onTextChanged:delay.restart()
                Keys.onDownPressed:results.incrementCurrentIndex()
                Keys.onUpPressed:results.decrementCurrentIndex()
                onAccepted:{
                    if(delay.running){delay.stop();popup.load()}
                    if(results.currentIndex>=0) {
                        const row=results.model[results.currentIndex]
                        root.pick(root.material?row.name:row.id)
                    }
                }
            }
            ListView {
                id:results;objectName:root.objectName+"Results";clip:true
                Layout.fillWidth:true;Layout.fillHeight:true
                boundsBehavior:Flickable.StopAtBounds
                ScrollBar.vertical:WorkbenchScrollBar {}
                delegate:ItemDelegate {
                    id:choice;required property var modelData;required property int index
                    readonly property string code:root.material?modelData.name:modelData.id
                    objectName:root.objectName+"Choice_"+code
                    width:results.width-13;height:51;hoverEnabled:true
                    onClicked:root.pick(code)
                    background:Rectangle {
                        color:choice.hovered||choice.ListView.isCurrentItem?Theme.selection:"transparent"
                        border.width:choice.hovered?1:0;border.color:Theme.accent;radius:3
                    }
                    contentItem:RowLayout {
                        ReferenceThumb {entry:choice.modelData;material:root.material;Layout.preferredWidth:38;Layout.preferredHeight:38}
                        ColumnLayout {
                            spacing:2;Layout.fillWidth:true
                            Label {text:choice.modelData.title||choice.modelData.name;elide:Text.ElideRight;Layout.fillWidth:true;color:Theme.text}
                            Label {text:choice.modelData.folder||choice.code;elide:Text.ElideMiddle;Layout.fillWidth:true;font.pixelSize:11;color:Theme.secondary}
                        }
                        Label {text:root.key===choice.code?"✓":"";color:Theme.accent}
                    }
                }
                Label {anchors.centerIn:parent;visible:!results.count;text:"没有匹配的结果";color:Theme.secondary}
            }
            RowLayout {
                visible:root.material&&root.allowManual
                Layout.fillWidth:true
                WorkbenchTextField {
                    id:state;Layout.fillWidth:true;placeholderText:"方块 ID 或完整方块状态"
                    text:root.selected
                    onAccepted:if(text.trim())root.pick(text.trim())
                }
                WorkbenchButton {text:"应用";enabled:!!state.text.trim();onClicked:root.pick(state.text.trim())}
            }
            WorkbenchButton {text:"清除引用";visible:root.allowClear;onClicked:root.pick("")}
        }
    }
}
