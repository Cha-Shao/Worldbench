import QtQuick

ReferencePicker {
    id: root
    required property var nodes
    property string nodeKind: "road"
    property string preferredId: ""
    readonly property int count: nodes.length
    readonly property string currentValue: nodes.some(n => n.id === preferredId) ? preferredId : (nodes[0]?.id || "")
    kind: "scene"
    enabled: count > 0
    compact: true
    selected: currentValue
    label: count ? "" : qsTr("暂无可连接节点")
    options: nodes.map(n => ({
        id: n.id, name: n.name, kind: nodeKind, sceneNode: true,
        subtitle: "X " + Math.round(n.position[0]) + "    Y " + (n.level ?? Math.round(n.position[1])) + "    Z " + Math.round(n.position[2])
    }))
    onChosen: id => preferredId = id
}
