import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Theme.js" as Theme

RowLayout {
    id: heading
    required property string title
    property string nodeType: ""
    property color nodeColor: Theme.accent
    property string glyph: ""
    property string viewportGlyph: ""
    property string shortcut: ""
    property alias titleName: label.objectName
    property alias helpName: info.objectName
    property alias hint: info.hint
    spacing: 6
    Layout.fillWidth: true
    Layout.preferredHeight: 40
    WorkbenchGlyph {
        visible: !heading.nodeType && !!heading.glyph
        kind: heading.glyph
        ink: Theme.accent
        Layout.preferredWidth: 24
        Layout.preferredHeight: 24
    }
    NodeGlyph {
        visible: !!heading.nodeType
        kind:heading.nodeType
        ink:heading.nodeColor
        Layout.preferredWidth:22
        Layout.preferredHeight:22
    }
    ViewportGlyph {
        visible: !!heading.viewportGlyph
        glyph: heading.viewportGlyph
        ink: Theme.accent
    }
    Label {
        id: label
        text: heading.title
        color: Theme.text
        font.pixelSize: 16
        font.bold: true
        elide: Text.ElideRight
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        ToolTip.visible: truncated && hover.hovered
        ToolTip.delay: 350
        ToolTip.text: text
        HoverHandler { id: hover }
    }
    Label { text: heading.shortcut; visible: !!text; color: Theme.muted }
    HelpIcon { id: info; hint: "" }
}
