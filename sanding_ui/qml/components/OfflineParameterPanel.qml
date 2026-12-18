import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// V1.25 工艺规划参数快照：来源核对、文件校验、原子应用与差异撤销。
Item {
    id: panel
    property string a1: "0"
    property string a2: "0"
    property string a3: "0"
    property string a4: "0"
    property string a5: "0"
    property string a6: "0"
    property string cycleText: "0.01"
    property string toolOffsetText: "0"
    property string wearOffsetText: "0"
    property bool handEyeMatched: true
    property bool tcpOrientationAvailable: true

    function syncFields() {
        const draft = OfflineController.parameterDraft || {}
        const values = draft.values || {}
        const joints = values.startJoints || []
        if (joints.length === 6) {
            panel.a1 = String(joints[0]); panel.a2 = String(joints[1]); panel.a3 = String(joints[2])
            panel.a4 = String(joints[3]); panel.a5 = String(joints[4]); panel.a6 = String(joints[5])
        }
        if (values.cycleTimeSec !== undefined) panel.cycleText = String(values.cycleTimeSec)
        const tool = values.tool || {}
        if (tool.toolOffsetMm !== undefined) panel.toolOffsetText = String(tool.toolOffsetMm)
        if (tool.wearOffsetMm !== undefined) panel.wearOffsetText = String(tool.wearOffsetMm)
    }
    Component.onCompleted: syncFields()
    Connections {
        target: OfflineController
        function onParameterChanged() { panel.syncFields() }
    }

    FilePickerDialog {
        parent: Overlay.overlay
        id: importDialog
        dialogTitle: "选择参数快照文件（JSON）"
        nameFilters: ["*.json", "*"]
        selectExisting: true
        startFolder: (typeof AppDataDir === "string") ? AppDataDir : ""
        onFileAccepted: OfflineController.importParameterFile(fileUrl)
    }
    FilePickerDialog {
        parent: Overlay.overlay
        id: saveDialog
        dialogTitle: "保存当前参数快照"
        nameFilters: ["*.json"]
        selectExisting: false
        startFolder: (typeof AppDataDir === "string") ? AppDataDir : ""
        onFileAccepted: OfflineController.saveParameterFile(fileUrl)
    }

    ScrollView {
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        ColumnLayout {
            width: parent.width
            spacing: 8 * UiMetrics.uiScale

            PanelSectionHeader { title: "坐标与来源核对" }
            RowLayout {
                spacing: 12 * UiMetrics.uiScale
                InspectionToggle {
                    text: "手眼时间匹配"
                    checked: panel.handEyeMatched
                    onCheckedChanged: panel.handEyeMatched = checked
                }
                InspectionToggle {
                    text: "四点法提供完整姿态"
                    checked: panel.tcpOrientationAvailable
                    onCheckedChanged: panel.tcpOrientationAvailable = checked
                }
                TechButton {
                    text: "核对来源"
                    onClicked: OfflineController.reviewParameterSources(panel.handEyeMatched,
                        panel.tcpOrientationAvailable,
                        CalibrationController.handEyeApplied ? CalibrationController.resultSource : "",
                        CalibrationController.tcpApplied ? CalibrationController.resultSource : "")
                }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                text: "来源状态：" + (CalibrationController.handEyeApplied ? "手眼已应用" : "手眼未应用")
                      + " · " + (CalibrationController.tcpApplied ? "TCP 已应用" : "TCP 未应用")
                      + (CalibrationController.tcpOrientationNote.length > 0 ? " · " + CalibrationController.tcpOrientationNote : "")
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: OfflineController.parameterSourceReview.ok === false ? Theme.statusWarning : Theme.textSecondary
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                text: JSON.stringify(OfflineController.parameterSourceReview, null, 2)
            }

            PanelSectionHeader { title: "参数文件与草稿" }
            RowLayout {
                spacing: 8 * UiMetrics.uiScale
                TechButton { text: "导入参数文件"; onClicked: importDialog.open() }
                TechButton { text: "保存当前快照"; enabled: OfflineController.parameterSnapshot.snapshotId !== undefined; onClicked: saveDialog.open() }
                TechButton { text: "取消编辑"; onClicked: OfflineController.cancelParameterEdit() }
            }
            ParameterInput { paramLabel: "快照标识"; paramValue: String(OfflineController.parameterDraft.snapshotId || ""); paramUnit: ""; editable: false }
            ParameterInput { paramLabel: "来源"; paramValue: String(OfflineController.parameterDraft.source || ""); paramUnit: ""; editable: false }
            ParameterInput { paramLabel: "单位"; paramValue: String(OfflineController.parameterDraft.unit || ""); paramUnit: ""; editable: false }
            GridLayout {
                Layout.fillWidth: true
                columns: 3
                columnSpacing: 8 * UiMetrics.uiScale
                rowSpacing: 8 * UiMetrics.uiScale
                ParameterInput { paramLabel: "A1"; paramValue: panel.a1; paramUnit: "°"; onValueChanged: panel.a1 = newValue }
                ParameterInput { paramLabel: "A2"; paramValue: panel.a2; paramUnit: "°"; onValueChanged: panel.a2 = newValue }
                ParameterInput { paramLabel: "A3"; paramValue: panel.a3; paramUnit: "°"; onValueChanged: panel.a3 = newValue }
                ParameterInput { paramLabel: "A4"; paramValue: panel.a4; paramUnit: "°"; onValueChanged: panel.a4 = newValue }
                ParameterInput { paramLabel: "A5"; paramValue: panel.a5; paramUnit: "°"; onValueChanged: panel.a5 = newValue }
                ParameterInput { paramLabel: "A6"; paramValue: panel.a6; paramUnit: "°"; onValueChanged: panel.a6 = newValue }
                ParameterInput { paramLabel: "设备周期"; paramValue: panel.cycleText; paramUnit: "s"; onValueChanged: panel.cycleText = newValue }
                ParameterInput { paramLabel: "工具偏置"; paramValue: panel.toolOffsetText; paramUnit: "mm"; onValueChanged: panel.toolOffsetText = newValue }
                ParameterInput { paramLabel: "磨损补偿"; paramValue: panel.wearOffsetText; paramUnit: "mm"; onValueChanged: panel.wearOffsetText = newValue }
            }
            RowLayout {
                spacing: 8 * UiMetrics.uiScale
                TechButton {
                    text: "更新草稿"
                    onClicked: OfflineController.updateParameterDraftFromFields(Number(panel.a1), Number(panel.a2),
                        Number(panel.a3), Number(panel.a4), Number(panel.a5), Number(panel.a6),
                        Number(panel.cycleText), Number(panel.toolOffsetText), Number(panel.wearOffsetText))
                }
                TechButton {
                    text: "应用草稿"
                    primary: true
                    onClicked: OfflineController.applyParameterDraft()
                }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Theme.textPrimary
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                text: "状态：" + OfflineController.parameterStatus
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: OfflineController.parameterApplyResult.ok === false ? Theme.statusWarning : Theme.textSecondary
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                text: "导入/应用结果：\n" + JSON.stringify(OfflineController.parameterImportResult, null, 2)
                      + "\n" + JSON.stringify(OfflineController.parameterApplyResult, null, 2)
            }
        }
    }
}
