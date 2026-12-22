import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Theme.js" as Theme

ItemDelegate {
    id:choice
    required property var modelData
    required property bool material
    readonly property string code:material?modelData.name:modelData.id
    property string imageName:"referenceImage-"+code
    property bool selected:false
    property bool showSettings:false
    signal configure()
    height:50
    padding:5
    hoverEnabled:true
    Accessible.name:modelData.title||modelData.name||code
    ToolTip.visible:hovered&&!configureButton.hovered
    ToolTip.delay:700
    ToolTip.text:code+(modelData.diagnostic?"\n"+modelData.diagnostic:"")
    background:MenuHighlight {active:choice.hovered||choice.highlighted;selected:choice.selected}
    contentItem:RowLayout {
        spacing:8
        ReferenceThumb {
            entry:choice.modelData;material:choice.material;imageName:choice.imageName
            Layout.preferredWidth:36;Layout.preferredHeight:36
        }
        ColumnLayout {
            spacing:2;Layout.fillWidth:true;Layout.minimumWidth:0
            Label {text:choice.modelData.title||choice.modelData.name;elide:Text.ElideRight;Layout.fillWidth:true;color:Theme.text}
            Label {text:choice.modelData.subtitle||choice.modelData.folder||choice.code;elide:Text.ElideMiddle;Layout.fillWidth:true;font.pixelSize:11;color:Theme.secondary}
        }
        Label {visible:choice.selected;text:"✓";color:Theme.accent}
        WorkbenchButton {
            id:configureButton
            objectName:"state_"+choice.code
            visible:choice.showSettings && choice.material && !!choice.modelData.hasProperties
            implicitWidth:30;flat:true
            Accessible.name:qsTr("调整方块状态");ToolTip.visible:hovered;ToolTip.text:Accessible.name
            contentItem:Item {WorkbenchGlyph {kind:"settings";anchors.centerIn:parent}}
            onClicked:choice.configure()
        }
    }
}
