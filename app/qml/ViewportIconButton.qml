import "Theme.js" as Theme
import QtQuick
import QtQuick.Controls
WorkbenchButton {
 id: root
 property string glyph
 property string hint
 implicitWidth:30;implicitHeight:28;leftPadding:3;rightPadding:3;topPadding:2;bottomPadding:2
 hoverEnabled:true;focusPolicy:Qt.NoFocus
 Accessible.name:hint
 ToolTip.visible:hovered;ToolTip.delay:450;ToolTip.text:hint
 background:Rectangle{radius:4;color:root.checked?Theme.selection:root.hovered?Theme.hover:"transparent";border.color:root.checked?Theme.accent:"transparent"}
 contentItem:ViewportGlyph {glyph:root.glyph}
}
