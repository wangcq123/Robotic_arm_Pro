import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// V1.30 机器人设备工程与通信适配离线核对界面。
Item {
    id: panel

    FilePickerDialog {
        parent: Overlay.overlay
        id: profileDialog
        dialogTitle: "选择工程适配档案（JSON）"
        nameFilters: ["*.json", "*"]
        selectExisting: true
        startFolder: (typeof AppDataDir === "string") ? AppDataDir : ""
        onFileAccepted: OfflineController.validateEngineeringFile(fileUrl)
    }
    FilePickerDialog {
        parent: Overlay.overlay
        id: compareDialog
        dialogTitle: "选择只读反馈核对数据（JSON）"
        nameFilters: ["*.json", "*"]
        selectExisting: true
        startFolder: (typeof AppDataDir === "string") ? AppDataDir : ""
        onFileAccepted: OfflineController.compareReadOnlyFeedbackFile(fileUrl)
    }

    ScrollView {
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        ColumnLayout {
            width: parent.width
            spacing: 8 * UiMetrics.uiScale
            PanelSectionHeader { title: "工程档案冻结与只读核对" }
            RowLayout {
                spacing: 8 * UiMetrics.uiScale
                TechButton { text: "校验工程档案"; onClicked: profileDialog.open() }
                TechButton { text: "只读核对反馈"; onClicked: compareDialog.open() }
                TechButton {
                    text: "工具事务门禁（未知示例）"
                    onClicked: OfflineController.evaluateToolTransaction(
                        {"writeAccepted": true, "readbackMatched": false, "explicitRecovery": false,
                         "rePrepared": false, "motionPrepRequested": true})
                }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Theme.textPrimary
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                text: "状态：" + OfflineController.engineeringStatus
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: OfflineController.engineeringResult.ok === false ? Theme.statusWarning : Theme.textSecondary
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                text: "工程/只读/工具事务结果：\n" + JSON.stringify(OfflineController.engineeringResult, null, 2)
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                text: "真实设备只读联调、现场部署与运动授权未执行；本页仅离线核对。"
            }
        }
    }
}
