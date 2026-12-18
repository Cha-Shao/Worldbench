import "Theme.js" as Theme
import QtQuick
import QtQuick.Controls
Menu {
 id:control
 implicitWidth:300
 padding:4
 background:Rectangle{color:Theme.panel;border.color:Theme.border;radius:4}
 delegate:ContextAction {}
}
