import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// V1.31 力传感器与主轴驱动回放会话：来源/单位/时效/健康状态与生命周期隔离。
Item {
    id: panel
    property string rpmText: "6000"
    property string toleranceText: "50"

    FilePickerDialog {
        parent: Overlay.overlay
        id: forceDialog
        dialogTitle: "选择力回放数据（JSON）"
        nameFilters: ["*.json", "*"]
        selectExisting: true
        startFolder: (typeof AppDataDir === "string") ? AppDataDir : ""
        onFileAccepted: OfflineController.replayForceFile(fileUrl)
    }
    FilePickerDialog {
        parent: Overlay.overlay
        id: spindleDialog
        dialogTitle: "选择主轴回放数据（JSON）"
        nameFilters: ["*.json", "*"]
        selectExisting: true
        startFolder: (typeof AppDataDir === "string") ? AppDataDir : ""
        onFileAccepted: OfflineController.replaySpindleFile(fileUrl)
    }

    ScrollView {
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        ColumnLayout {
            width: parent.width
            spacing: 8 * UiMetrics.uiScale
            PanelSectionHeader { title: "力传感器会话" }
            RowLayout {
                spacing: 8 * UiMetrics.uiScale
                TechButton {
                    text: "建立力会话"
                    onClicked: OfflineController.beginForceSession("ui-force-session", "replay", "N/Nm",
                        true, 0, 1000, 100, [10, 2, 3, 1, 1, 1], 1e-6)
                }
                TechButton { text: "回放力数据"; onClicked: forceDialog.open() }
                TechButton { text: "断开"; onClicked: OfflineController.disconnectForceSession() }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                text: JSON.stringify(OfflineController.forceStatus, null, 2)
            }
            PanelSectionHeader { title: "主轴驱动会话" }
            RowLayout {
                spacing: 8 * UiMetrics.uiScale
                TechButton {
                    text: "建立主轴会话"
                    onClicked: OfflineController.beginSpindleSession("ui-spindle-session", "replay")
                }
                ParameterInput { paramLabel: "目标转速"; paramValue: panel.rpmText; paramUnit: "rpm"; onValueChanged: panel.rpmText = newValue }
                TechButton { text: "设定转速"; onClicked: OfflineController.requestSpindleSpeed(Number(panel.rpmText)) }
                ParameterInput { paramLabel: "容差"; paramValue: panel.toleranceText; paramUnit: "rpm"; onValueChanged: panel.toleranceText = newValue }
                TechButton { text: "回放反馈"; onClicked: spindleDialog.open() }
                TechButton { text: "断开"; onClicked: OfflineController.disconnectSpindleSession() }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Theme.textPrimary
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                text: "状态：" + OfflineController.driverStatus
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                text: JSON.stringify(OfflineController.spindleStatus, null, 2)
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Theme.statusWarning
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                text: "真实传感器与主轴未接入；回放仅验证离线逻辑，断开不自动重启。"
            }
        }
    }
}
