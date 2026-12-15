import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Theme.js" as Theme

ColumnLayout {
    id: stack
    required property var part
    required property var editor
    readonly property var items: part.modifiers || []
    property var folded: ({})
    spacing: 5

    component StackButton: ViewportIconButton {
        Layout.preferredWidth: 24
        leftPadding: 0
        rightPadding: 0
    }

    component ModifierIcon: Canvas {
        required property bool mirror
        property color ink: Theme.accent
        implicitWidth: 18
        implicitHeight: 18
        onMirrorChanged: requestPaint()
        onInkChanged: requestPaint()
        onPaint: {
            const c = getContext("2d")
            c.reset()
            c.scale(width / 20, height / 20)
            c.lineWidth = 1.55
            c.strokeStyle = ink
            c.lineCap = "round"
            c.lineJoin = "round"
            c.beginPath()
            if (mirror) {
                c.moveTo(10, 1.5)
                c.lineTo(10, 18.5)
                for (const sign of [-1, 1]) {
                    c.moveTo(10 + sign * 3, 4)
                    c.lineTo(10 + sign * 3, 16)
                    c.lineTo(10 + sign * 9, 16)
                    c.closePath()
                }
            } else {
                for (let i = 0; i < 3; ++i)
                    c.rect(1 + i * 6.75, 5, 4, 10)
            }
            c.stroke()
        }
    }

    component ModifierChoice: MenuItem {
        id: choice
        required property string kind
        implicitHeight: 34
        leftPadding: 10
        rightPadding: 10
        contentItem: RowLayout {
            spacing: 10
            ModifierIcon { mirror: choice.kind === "mirror" }
            Label {
                text: choice.text
                color: Theme.text
                Layout.fillWidth: true
            }
        }
        background: Rectangle {
            radius: Theme.radius
            color: choice.highlighted ? Theme.selection : "transparent"
        }
        onTriggered: stack.editor.command("modifier", {
            id: stack.part.id, operation: "add", type: kind
        })
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 4
        Label {
            Layout.fillWidth: true
            text: "修改器  " + stack.items.length + "/8"
            font.bold: true
            color: stack.items.length === 8 ? Theme.warning : Theme.text
        }
        WorkbenchButton {
            id: addButton
            objectName: "builderAddModifier"
            text: "＋ 添加"
            enabled: stack.items.length < 8
            checked: choices.visible
            onClicked: choices.open()
            Menu {
                id: choices
                width: 154
                x: addButton.width - width
                y: addButton.height + 3
                margins: 6
                padding: 4
                popupType: Popup.Item
                background: Rectangle {
                    color: Theme.raised
                    border.color: Theme.border
                    radius: Theme.radius
                }
                ModifierChoice {
                    objectName: "builderAddArrayModifier"
                    kind: "array"
                    text: "阵列"
                }
                ModifierChoice {
                    objectName: "builderAddMirrorModifier"
                    kind: "mirror"
                    text: "镜像"
                }
            }
        }
    }

    Repeater {
        model: stack.items.length
        delegate: Rectangle {
            id: row
            required property int index
            readonly property var entry: stack.items[index] || ({})
            readonly property bool mirror: entry.type === "mirror"
            readonly property bool expanded: !stack.folded[entry.id]
            Layout.fillWidth: true
            implicitHeight: content.implicitHeight + 2
            color: Theme.panel
            border.color: Theme.border
            radius: Theme.radius

            function change(data) {
                if (!entry.id)
                    return false
                data.id = stack.part.id
                data.modifierId = entry.id
                data.operation = data.operation || "update"
                return stack.editor.command("modifier", data)
            }

            ColumnLayout {
                id: content
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.margins: 1
                y: 1
                spacing: 0
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 30
                    color: Theme.raised
                    RowLayout {
                        anchors.fill: parent
                        spacing: 0
                        StackButton {
                            objectName: "modifierFold_" + row.index
                            glyph: "collapse"
                            rotation: row.expanded ? -90 : 180
                            hint: row.expanded ? "折叠" : "展开"
                            onClicked: {
                                let next = Object.assign({}, stack.folded)
                                next[row.entry.id] = row.expanded
                                stack.folded = next
                            }
                        }
                        ModifierIcon {
                            mirror: row.mirror
                            ink: row.entry.enabled ? Theme.accent : Theme.muted
                            Layout.rightMargin: 4
                            Layout.preferredWidth: 15
                            Layout.preferredHeight: 15
                        }
                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            elide: Text.ElideRight
                            text: row.mirror ? "镜像  " + (row.entry.axis || "x").toUpperCase() : "阵列 ×" + (row.entry.count || 2)
                            color: row.entry.enabled ? Theme.text : Theme.muted
                            font.pixelSize: 12
                            font.bold: true
                        }
                        StackButton {
                            glyph: row.entry.enabled ? "eye" : "eyeOff"
                            hint: row.entry.enabled ? "停用修改器" : "启用修改器"
                            onClicked: row.change({ enabled: !row.entry.enabled })
                        }
                        StackButton {
                            glyph: "collapse"
                            rotation: 90
                            hint: "上移"
                            enabled: row.index > 0
                            opacity: enabled ? 1 : 0.28
                            onClicked: row.change({operation: "move", direction: -1})
                        }
                        StackButton {
                            glyph: "collapse"
                            rotation: -90
                            hint: "下移"
                            enabled: row.index + 1 < stack.items.length
                            opacity: enabled ? 1 : 0.28
                            onClicked: row.change({operation: "move", direction: 1})
                        }
                        StackButton {
                            glyph: "duplicate"
                            hint: "复制修改器"
                            enabled: stack.items.length < 8
                            opacity: enabled ? 1 : 0.28
                            onClicked: row.change({operation: "duplicate"})
                        }
                        StackButton {
                            glyph: "close"
                            hint: "移除修改器"
                            onClicked: row.change({operation: "remove"})
                        }
                    }
                }
                ColumnLayout {
                    visible: row.expanded
                    Layout.fillWidth: true
                    Layout.margins: 7
                    spacing: 5
                    RowLayout {
                        Layout.fillWidth: true
                        Label {
                            text: row.mirror ? "镜像轴" : "数量"
                            color: Theme.secondary
                            Layout.fillWidth: true
                        }
                        Repeater {
                            model: row.mirror ? ["x", "z"] : []
                            delegate: WorkbenchButton {
                                required property string modelData
                                text: modelData.toUpperCase()
                                checked: row.entry.axis === modelData
                                Layout.preferredWidth: 40
                                ToolTip.visible: hovered
                                ToolTip.text: "沿局部 " + text + " 轴正向边界镜像"
                                onClicked: row.change({axis: modelData})
                            }
                        }
                        WorkbenchSpinBox {
                            id: amount
                            objectName: "builderArrayCount"
                            visible: !row.mirror
                            Layout.preferredWidth: 82
                            from: 2
                            to: 128
                            function sync() {
                                value = Qt.binding(function() { return row.entry.count || 2 })
                            }
                            Component.onCompleted: sync()
                            function submit() {
                                if (row.entry.count !== value)
                                    row.change({count: value})
                                sync()
                            }
                            onValueModified: if (!scrubbing) submit()
                            onScrubFinished: function(cancelled) {
                                if (!cancelled) submit()
                                else sync()
                            }
                        }
                        WorkbenchButton {
                            objectName: row.mirror ? "builderApplyMirrorModifier" : "builderApplyArrayModifier"
                            text: "应用"
                            enabled: !!row.entry.enabled
                            ToolTip.visible: hovered
                            ToolTip.text: "将本项及上方启用的效果写入方块并移除这些层，原形状转为普通部件。可撤销。"
                            onClicked: row.change({operation: "apply"})
                        }
                    }
                    Repeater {
                        model: row.mirror ? 0 : 2
                        delegate: ColumnLayout {
                            id: offset
                            required property int index
                            readonly property string flag: index === 0 ? "relative" : "constant"
                            readonly property string key: flag + "Offset"
                            Layout.fillWidth: true
                            spacing: 2
                            WorkbenchCheckBox {
                                text: offset.index === 0 ? "相对偏移  × 尺寸" : "固定偏移  / 格"
                                checked: !!row.entry[offset.flag]
                                onToggled: {
                                    let data = {}
                                    data[offset.flag] = checked
                                    row.change(data)
                                }
                            }
                            RowLayout {
                                visible: !!row.entry[offset.flag]
                                Layout.fillWidth: true
                                spacing: 3
                                Repeater {
                                    model: 3
                                    delegate: WorkbenchTextField {
                                        required property int index
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        Layout.preferredWidth: 1
                                        leftPadding: 19
                                        readonly property real current: (row.entry[offset.key] || [0,0,0])[index]
                                        text: String(current)
                                        Label {
                                            text: ["X", "Y", "Z"][parent.index]
                                            anchors.left: parent.left
                                            anchors.leftMargin: 6
                                            anchors.verticalCenter: parent.verticalCenter
                                            color: ["#ef6666", "#76d789", "#70a9ff"][parent.index]
                                        }
                                        function finish() {
                                            let n = Number(text)
                                            if (offset.index === 1) n = Math.round(n)
                                            if (text.trim() && isFinite(n) && n !== current && row.entry[offset.key]) {
                                                let data = {}
                                                let v = row.entry[offset.key].slice()
                                                v[index] = n
                                                data[offset.key] = v
                                                row.change(data)
                                            }
                                            text = Qt.binding(function() { return String(current) })
                                        }
                                        onEditingFinished: finish()
                                        Keys.onEscapePressed: { text = String(current); focus = false }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
