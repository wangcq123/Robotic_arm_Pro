import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// V1.26 KR210 六轴三维模型绑定、层级校核与迟到加载隔离。
Item {
    id: panel
    property string changedJointText: "0"
    property string deltaDegText: "5"
    property string timeText: "0"

    FilePickerDialog {
        parent: Overlay.overlay
        id: modelDialog
        dialogTitle: "选择模型绑定文件（JSON）"
        nameFilters: ["*.json", "*"]
        selectExisting: true
        startFolder: (typeof AppDataDir === "string") ? AppDataDir : ""
        onFileAccepted: OfflineController.loadModelBindingFile(fileUrl)
    }

    ScrollView {
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        ColumnLayout {
            width: parent.width
            spacing: 8 * UiMetrics.uiScale
            PanelSectionHeader { title: "模型绑定与关节层级" }
            RowLayout {
                spacing: 8 * UiMetrics.uiScale
                TechButton { text: "加载模型档案"; onClicked: modelDialog.open() }
                ParameterInput { paramLabel: "关节"; paramValue: panel.changedJointText; paramUnit: "1-6"; onValueChanged: panel.changedJointText = newValue }
                ParameterInput { paramLabel: "变化量"; paramValue: panel.deltaDegText; paramUnit: "°"; onValueChanged: panel.deltaDegText = newValue }
                TechButton {
                    text: "校核层级"
                    onClicked: OfflineController.verifyModelHierarchy(Number(panel.changedJointText) - 1, Number(panel.deltaDegText))
                }
            }
            RowLayout {
                spacing: 8 * UiMetrics.uiScale
                ParameterInput { paramLabel: "时间戳"; paramValue: panel.timeText; paramUnit: "s"; onValueChanged: panel.timeText = newValue }
                TechButton { text: "定位同帧姿态"; onClicked: OfflineController.sampleModelAt(Number(panel.timeText)) }
                TechButton { text: "开始加载"; onClicked: OfflineController.beginModelLoad("model-" + panel.timeText) }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Theme.textPrimary
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                text: "状态：" + OfflineController.modelStatus
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: OfflineController.modelBinding.ok === false ? Theme.statusWarning : Theme.textSecondary
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                text: "绑定/帧/层级：\n" + JSON.stringify(OfflineController.modelBinding, null, 2)
                      + "\n" + JSON.stringify(OfflineController.modelFrame, null, 2)
                      + "\n" + JSON.stringify(OfflineController.modelHierarchy, null, 2)
            }
        }
    }
}
