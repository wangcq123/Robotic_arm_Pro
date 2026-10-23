import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import Qt.labs.folderlistmodel 2.12

// 自定义文件选择对话框。
// 替换 QtQuick.Dialogs 1.x 的 FileDialog：其内部 DefaultFileDialog 存在
// implicitHeight 绑定环（Qt 5.15 已知问题），这里改用 QtQuick.Controls 2.15
// 实现，支持目录导航、名称过滤与打开/保存两种模式。
Dialog {
    id: root
    modal: true
    focus: true

    property string dialogTitle: "选择文件"
    property var nameFilters: []
    property bool selectExisting: true          // true=打开, false=保存
    property string startFolder: ""             // 起始目录（file URL），默认用户主目录
    property string selectedFileUrl: ""

    signal fileAccepted(string fileUrl)

    property string currentFolder: ""
    property string selectedFileName: ""

    x: (parent.width - width) / 2
    y: (parent.height - height) / 2
    width: 600 * UiMetrics.uiScale
    height: 480 * UiMetrics.uiScale

    onOpened: {
        root.currentFolder = (root.startFolder !== "" && folderIsValid(toUrl(root.startFolder)))
            ? toUrl(root.startFolder) : defaultFolder()
        root.selectedFileName = ""
        root.selectedFileUrl = ""
        listView.currentIndex = -1
    }

    function toUrl(p) {
        if (p === "") return ""
        return p.indexOf("file://") === 0 ? p : "file://" + p
    }
    function defaultFolder() {
        if (typeof AppHomeDir === "string" && AppHomeDir !== "") return toUrl(AppHomeDir)
        return "file:///home"
    }
    function folderIsValid(url) {
        return url !== "" && url.length > 7
    }
    function acceptFile(url) {
        root.selectedFileUrl = url
        root.fileAccepted(url)
        root.close()
    }
    function accept() {
        if (root.selectExisting) {
            if (root.selectedFileUrl !== "") acceptFile(root.selectedFileUrl)
        } else {
            const name = root.selectedFileName.trim()
            if (name !== "") acceptFile(root.currentFolder.replace(/\/+$/, "") + "/" + name)
        }
    }

    background: Rectangle {
        radius: ((Theme.radiusMedium) * UiMetrics.uiScale) + 2
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: "transparent"
            border.color: Theme.accent
            border.width: 3 * UiMetrics.uiScale
            opacity: 0.28
        }
        Rectangle {
            anchors.fill: parent
            anchors.margins: 4
            radius: ((Theme.radiusMedium) * UiMetrics.uiScale)
            gradient: Gradient {
                GradientStop { position: 0.0; color: Theme.bgCardTop }
                GradientStop { position: 1.0; color: Theme.bgCardBottom }
            }
            border.color: Theme.divider
            border.width: 1
        }
    }

    header: Item {
        height: 44 * UiMetrics.uiScale
        Text {
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
            anchors.leftMargin: 16 * UiMetrics.uiScale
            text: root.dialogTitle
            color: Theme.textPrimary
            font.pixelSize: ((Theme.fontSizeCardTitle) * UiMetrics.uiScale)
            font.bold: true
            style: Text.Sunken
            styleColor: Theme.primaryCyanBorder
        }
    }

    contentItem: ColumnLayout {
        spacing: 8 * UiMetrics.uiScale

        // 地址栏 + 向上按钮
        RowLayout {
            Layout.fillWidth: true
            spacing: 8 * UiMetrics.uiScale

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: Theme.heightControl * UiMetrics.uiScale
                color: Theme.bgSlot
                border.color: Theme.borderMuted
                radius: 4
                Text {
                    anchors.fill: parent
                    anchors.leftMargin: 8 * UiMetrics.uiScale
                    anchors.rightMargin: 8 * UiMetrics.uiScale
                    text: root.currentFolder
                    color: Theme.textSecondary
                    font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                    elide: Text.ElideMiddle
                    verticalAlignment: Text.AlignVCenter
                }
            }

            TechButton {
                text: "向上"
                enabled: folderModel.parentFolder !== ""
                onClicked: root.currentFolder = folderModel.parentFolder
            }
        }

        // 文件列表
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: Theme.bgCardTop
            border.color: Theme.divider
            radius: 4

            ListView {
                id: listView
                anchors.fill: parent
                anchors.margins: 4 * UiMetrics.uiScale
                clip: true
                model: FolderListModel {
                    id: folderModel
                    folder: root.currentFolder
                    nameFilters: root.nameFilters
                    showDirs: true
                    showFiles: true
                    caseSensitive: false
                    sortField: FolderListModel.Name
                }

                delegate: Item {
                    id: fileItem
                    width: listView.width
                    height: 30 * UiMetrics.uiScale

                    Rectangle {
                        anchors.fill: parent
                        color: listView.currentIndex === index
                               ? Theme.borderMuted : (fileItemMouse.containsMouse ? Theme.bgCardTop : "transparent")
                    }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8 * UiMetrics.uiScale
                        anchors.rightMargin: 8 * UiMetrics.uiScale
                        spacing: 8 * UiMetrics.uiScale

                        Text {
                            text: model.fileIsDir ? "▸" : "▪"
                            color: model.fileIsDir ? Theme.accent : Theme.textSecondary
                            font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                        }
                        Text {
                            Layout.fillWidth: true
                            text: model.fileName
                            color: model.fileIsDir ? Theme.textPrimary : Theme.textSecondary
                            font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                            elide: Text.ElideMiddle
                        }
                    }
                    MouseArea {
                        id: fileItemMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            listView.currentIndex = index
                            if (!model.fileIsDir) {
                                root.selectedFileName = model.fileName
                                root.selectedFileUrl = model.fileURL
                            }
                        }
                        onDoubleClicked: {
                            if (model.fileIsDir) {
                                root.currentFolder = model.fileURL
                            } else {
                                root.acceptFile(model.fileURL)
                            }
                        }
                    }
                }

                // 空目录提示
                Text {
                    anchors.centerIn: parent
                    visible: listView.count === 0
                    text: "当前目录无匹配文件"
                    color: Theme.textDisabled
                    font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                }
            }
        }

        // 保存模式：文件名输入
        TextField {
            id: fileNameField
            visible: !root.selectExisting
            Layout.fillWidth: true
            placeholderText: "请输入文件名"
            text: root.selectedFileName
            color: Theme.textPrimary
            font.pixelSize: ((Theme.fontSizeNormal) * UiMetrics.uiScale)
            onTextChanged: root.selectedFileName = text
            background: Rectangle {
                color: Theme.bgSlot
                border.color: Theme.borderMuted
                radius: 4
            }
        }

        // 底部按钮
        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            TechButton { text: "取消"; onClicked: root.close() }
            TechButton {
                text: root.selectExisting ? "打开" : "保存"
                enabled: root.selectExisting ? root.selectedFileUrl !== ""
                                             : root.selectedFileName.trim() !== ""
                onClicked: root.accept()
            }
        }
    }
}
