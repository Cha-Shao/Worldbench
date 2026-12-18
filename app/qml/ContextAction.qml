import QtQuick
import QtQuick.Controls
import "Theme.js" as Theme

MenuItem {
    id: row
    property string shortcutText:""
    implicitHeight:30
    hoverEnabled:true
    contentItem: Item {
        implicitWidth:220
        implicitHeight:22
        Text {
            anchors.left:parent.left;anchors.right:key.left;anchors.verticalCenter:parent.verticalCenter
            leftPadding:10;rightPadding:10;text:row.text;font:row.font
            elide:Text.ElideRight;color:row.enabled?Theme.text:Theme.muted
        }
        Text {
            id:key
            anchors.right:parent.right;anchors.verticalCenter:parent.verticalCenter
            rightPadding:10;text:row.shortcutText;font:row.font;color:Theme.secondary
        }
    }
    background:Rectangle {
        radius:3
        readonly property bool active:row.enabled && (row.highlighted||row.hovered)
        color:active?Theme.selection:"transparent"
        border.width:active?1:0;border.color:Theme.accent
    }
}
