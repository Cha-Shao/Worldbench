import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Theme.js" as Theme
Rectangle {
    id:hub;objectName:"projectHub";color:Theme.window
    signal newRequested()
    signal openRequested()
    signal minecraftRequested()
    signal projectRequested(string path)
    signal returnRequested()
    signal updatesRequested()
    MouseArea {anchors.fill:parent;acceptedButtons:Qt.AllButtons}
    RowLayout {
        anchors.fill:parent;anchors.margins:48;spacing:40
        ColumnLayout {
            Layout.preferredWidth:280;Layout.maximumWidth:300;Layout.minimumWidth:260;Layout.fillHeight:true;spacing:18
            Image { source: "qrc:/worldbench.png"; Layout.preferredWidth: 84; Layout.preferredHeight: 84; mipmap: true }
            Label { text: "Worldbench"; font.pixelSize: 30; font.weight: Font.DemiBold; color: Theme.text }
            Label { text: qsTr("项目与资产工作空间    ") + Qt.application.version; font.pixelSize: 13; color: Theme.secondary }
            Item{Layout.preferredHeight:20}
            WorkbenchButton{objectName:"hubNewProject";text:qsTr("＋ 新建项目");Layout.fillWidth:true;implicitHeight:44;onClicked:hub.newRequested()}
            WorkbenchButton{objectName:"hubOpenProject";text:qsTr("打开已有项目…");Layout.fillWidth:true;implicitHeight:40;onClicked:hub.openRequested()}
            WorkbenchButton{objectName:"hubImportMinecraft";text:qsTr("导入 Minecraft 存档…");Layout.fillWidth:true;implicitHeight:40;onClicked:hub.minecraftRequested()}
            WorkbenchButton{text:qsTr("返回当前工程");visible:!!editor.projectPath;Layout.fillWidth:true;onClicked:hub.returnRequested()}
            Item{Layout.fillHeight:true}
            WorkbenchButton { text: qsTr("检查更新…"); flat: true; enabled: !updater.downloading; onClicked: hub.updatesRequested() }
            Label{text:qsTr("每个项目拥有独立 Content 目录。\n共享素材可复制到任意项目。");wrapMode:Text.WordWrap;Layout.fillWidth:true;color:Theme.muted;font.pixelSize:12}
        }
        Rectangle{Layout.preferredWidth:1;Layout.fillHeight:true;color:Theme.border}
        ColumnLayout {
            Layout.fillWidth:true;Layout.fillHeight:true;spacing:16
            RowLayout{Layout.fillWidth:true;Label{text:qsTr("最近项目");font.pixelSize:24;color:Theme.text}Item{Layout.fillWidth:true}Label{text:editor.recentProjects.length+qsTr(" 个项目");color:Theme.muted}}
            ListView {
                objectName:"recentProjects";Layout.fillWidth:true;Layout.fillHeight:true;clip:true;spacing:8;model:hub.visible ? editor.recentProjects : []
                ScrollBar.vertical: WorkbenchScrollBar {}
                delegate:Rectangle {
                    required property var modelData;width:ListView.view.width-16;height:102;color:open.hovered?Theme.hover:Theme.panel;border.color:Theme.border;radius:6
                    RowLayout {anchors.fill:parent;anchors.margins:12;spacing:14
                    Image {
                        objectName: "projectCover"
                        Layout.preferredWidth: 122; Layout.preferredHeight: 76
                        source: modelData.thumbnail || "qrc:/landscape.png"
                        asynchronous: true; cache: false; fillMode: Image.PreserveAspectCrop
                        clip: true; mipmap: true
                    }
                        ColumnLayout {Layout.fillWidth:true;spacing:6
                            Label{text:modelData.name;elide:Text.ElideRight;Layout.fillWidth:true;font.pixelSize:16;color:Theme.text}
                            Label{text:modelData.path;elide:Text.ElideMiddle;Layout.fillWidth:true;color:Theme.secondary;font.pixelSize:12}
                            Label{text:modelData.exists?qsTr("最近打开 · ")+modelData.opened:qsTr("路径不存在 · 可通过“打开已有项目”重新定位");color:modelData.exists?Theme.muted:Theme.accent;font.pixelSize:11}
                        }
                        WorkbenchButton{id:open;text:qsTr("打开");enabled:modelData.exists;onClicked:{hub.projectRequested(modelData.path)}}
                        WorkbenchButton{text:qsTr("移出列表");flat:true;onClicked:editor.forgetRecentProject(modelData.path)}
                    }
                }
                Label{anchors.centerIn:parent;visible:parent.count===0;text:qsTr("从创建第一个项目开始");color:Theme.secondary}
            }
        }
    }
}
