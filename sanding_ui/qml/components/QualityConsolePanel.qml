import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// V1.33 质量检测与生产报告：复扫关联、偏差图例/统计、历史查询与返修草稿。
Item {
    id: panel
    property string workpieceFilter: ""
    property string dateFromFilter: ""
    property string dateToFilter: ""
    property string operatorName: "operator"
    property string reportDigest: ""

    FilePickerDialog {
        parent: Overlay.overlay
        id: rescanDialog
        dialogTitle: "选择复扫关联数据（JSON）"
        nameFilters: ["*.json", "*"]
        selectExisting: true
        startFolder: (typeof AppDataDir === "string") ? AppDataDir : ""
        onFileAccepted: OfflineController.associateRescanFile(fileUrl)
    }
    FilePickerDialog {
        parent: Overlay.overlay
        id: reportDialog
        dialogTitle: "选择生产证据报告（JSON）"
        nameFilters: ["*.json", "*"]
        selectExisting: true
        startFolder: (typeof AppDataDir === "string") ? AppDataDir : ""
        onFileAccepted: OfflineController.openQualityReportFile(fileUrl, panel.workpieceFilter, "")
    }
    FilePickerDialog {
        parent: Overlay.overlay
        id: reworkDialog
        dialogTitle: "选择返修建议（JSON）"
        nameFilters: ["*.json", "*"]
        selectExisting: true
        startFolder: (typeof AppDataDir === "string") ? AppDataDir : ""
        onFileAccepted: OfflineController.createReworkDraftFile(fileUrl, panel.operatorName, panel.reportDigest)
    }

    ScrollView {
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        ColumnLayout {
            width: parent.width
            spacing: 8 * UiMetrics.uiScale
            PanelSectionHeader { title: "复扫关联与偏差图例" }
            RowLayout {
                spacing: 8 * UiMetrics.uiScale
                TechButton { text: "关联复扫数据"; onClicked: rescanDialog.open() }
                TechButton { text: "打开报告"; onClicked: reportDialog.open() }
                TechButton { text: "创建返修草稿"; onClicked: reworkDialog.open() }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Theme.textPrimary
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                text: "状态：" + OfflineController.qualityStatus
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: OfflineController.qualityState.qualified === false ? Theme.statusWarning : Theme.textSecondary
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                text: "偏差图例：" + String((OfflineController.qualityState.deviation || {}).legendUnit || "mm")
                      + " · 正向：" + String((OfflineController.qualityState.deviation || {}).positiveLabel || "--")
                      + " · 负向：" + String((OfflineController.qualityState.deviation || {}).negativeLabel || "--")
                      + " · " + String((OfflineController.qualityState.deviation || {}).unknownLabel || "")
            }
            PanelSectionHeader { title: "历史报告查询" }
            RowLayout {
                spacing: 8 * UiMetrics.uiScale
                ParameterInput { paramLabel: "工件标识"; paramValue: panel.workpieceFilter; paramUnit: ""; onValueChanged: panel.workpieceFilter = newValue }
                ParameterInput { paramLabel: "起始日期"; paramValue: panel.dateFromFilter; paramUnit: "YYYY-MM-DD"; onValueChanged: panel.dateFromFilter = newValue }
                ParameterInput { paramLabel: "结束日期"; paramValue: panel.dateToFilter; paramUnit: "YYYY-MM-DD"; onValueChanged: panel.dateToFilter = newValue }
                TechButton {
                    text: "查询"
                    onClicked: OfflineController.queryQualityHistory(panel.workpieceFilter, panel.dateFromFilter, panel.dateToFilter, false)
                }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                text: "质量状态/返修草稿：\n" + JSON.stringify(OfflineController.qualityState, null, 2)
                      + "\n" + JSON.stringify(OfflineController.reworkDraft, null, 2)
            }
        }
    }
}
