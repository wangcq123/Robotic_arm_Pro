import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// V1.32 自动打磨执行闭环离线状态机：启动门禁、反馈推进、异常停止与中断恢复。
Item {
    id: panel
    property string anomalyText: "overforce"

    FilePickerDialog {
        parent: Overlay.overlay
        id: startDialog
        dialogTitle: "选择监督执行启动请求（JSON）"
        nameFilters: ["*.json", "*"]
        selectExisting: true
        startFolder: (typeof AppDataDir === "string") ? AppDataDir : ""
        onFileAccepted: OfflineController.startSupervisedFile(fileUrl)
    }
    FilePickerDialog {
        parent: Overlay.overlay
        id: snapshotOpenDialog
        dialogTitle: "重开中断快照（JSON）"
        nameFilters: ["*.json", "*"]
        selectExisting: true
        startFolder: (typeof AppDataDir === "string") ? AppDataDir : ""
        onFileAccepted: OfflineController.loadSupervisedSnapshot(fileUrl)
    }
    FilePickerDialog {
        parent: Overlay.overlay
        id: snapshotSaveDialog
        dialogTitle: "保存中断快照"
        nameFilters: ["*.json"]
        selectExisting: false
        startFolder: (typeof AppDataDir === "string") ? AppDataDir : ""
        onFileAccepted: OfflineController.saveSupervisedSnapshot(fileUrl)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8 * UiMetrics.uiScale
        PanelSectionHeader { title: "监督执行（离线状态机，不下发设备）" }
        RowLayout {
            spacing: 8 * UiMetrics.uiScale
            TechButton { text: "载入启动请求"; onClicked: startDialog.open() }
            TechButton { text: "确认停止"; onClicked: OfflineController.confirmSupervisedStop() }
            TechButton { text: "保存快照"; onClicked: snapshotSaveDialog.open() }
            TechButton { text: "重开快照"; onClicked: snapshotOpenDialog.open() }
        }
        RowLayout {
            spacing: 8 * UiMetrics.uiScale
            ParameterInput { paramLabel: "异常类型"; paramValue: panel.anomalyText; paramUnit: ""; onValueChanged: panel.anomalyText = newValue }
            TechButton {
                text: "触发异常停止"
                onClicked: OfflineController.superviseAnomaly(panel.anomalyText,
                    {"ok": false, "stopTriggered": true, "locked": true, "code": "SUPERVISED_STOP", "reason": "离线异常评审"},
                    {"contactEntryAllowed": false, "code": "SPINDLE_OK", "reason": ""})
            }
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            color: Theme.textPrimary
            font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
            text: "状态：" + OfflineController.supervisedStatus
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
            text: "执行状态/最近结果/恢复决策：\n" + JSON.stringify(OfflineController.supervisedState, null, 2)
                  + "\n" + JSON.stringify(OfflineController.supervisedLastResult, null, 2)
                  + "\n" + JSON.stringify(OfflineController.recoveryDecision, null, 2)
        }
    }
}
