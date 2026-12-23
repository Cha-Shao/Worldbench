import QtQuick
import "Theme.js" as Theme

Rectangle {
    id: thumb
    property var entry:({})
    property bool material:false
    property string completed:""
    property string version:""
    property string imageName:"referenceImage-"+assetId
    readonly property string key:version || entry.previewKey || ""
    readonly property string assetId:entry.id || ""
    readonly property string url: {
        if(!visible)return ""
        if(material)return entry.thumbnail||""
        if(!assetId||entry.sceneNode)return ""
        return completed||editor.requestAssetThumbnail(assetId,key)
    }
    onKeyChanged:completed=""
    onAssetIdChanged:completed=""
    radius:3;color:material?(entry.color||Theme.field):Theme.field
    Connections {
        target:thumb.material ? null : (editor || null)
        function onAssetThumbnailReady(id,version,data) {
            if(id===thumb.assetId && version===thumb.key)thumb.completed=data
        }
    }
    Image {
        objectName:thumb.imageName
        anchors.fill:parent;anchors.margins:2;source:thumb.url
        asynchronous:true;smooth:!thumb.material;fillMode:Image.PreserveAspectFit
    }
    Text {
        visible:thumb.material && !!thumb.entry.fallback
        anchors.right:parent.right;anchors.top:parent.top
        text:"!";font.bold:true;color:Theme.warning
    }
    WorkbenchGlyph {
        visible:!thumb.url && !thumb.material;anchors.centerIn:parent
        kind:thumb.entry.kind||"open";ink:thumb.entry.sceneNode?Theme.secondary:Theme.muted
    }
}
