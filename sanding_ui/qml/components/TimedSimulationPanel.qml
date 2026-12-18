import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// V1.28 定时轨迹仿真与最终预检：同一时间轴联动播放器、阶段分色、问题定位与旧报告撤销。
Item {
    id: panel
    property string seekText: "0"
    property string stepText: "0.1"
    property string rateText: "1.0"

    function stageColor(token) {
        if (token === "green") return Theme.statusNormal
        if (token === "yellow") return Theme.statusWarning
        if (token === "purple") return Theme.accent
        return Theme.textSecondary
    }

    FilePickerDialog {
        parent: Overlay.overlay
        id: simDialog
        dialogTitle: "选择定时仿真数据文件（JSON）"
        nameFilters: ["*.json", "*"]
        selectExisting: true
        startFolder: (typeof AppDataDir === "string") ? AppDataDir : ""
        onFileAccepted: OfflineController.loadTimedSimulationFile(fileUrl)
    }

    ScrollView {
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        ColumnLayout {
            width: parent.width
            spacing: 8 * UiMetrics.uiScale
            PanelSectionHeader { title: "定时仿真播放器（只读）" }
            RowLayout {
                spacing: 8 * UiMetrics.uiScale
                TechButton { text: "载入离线预检轨迹"; onClicked: OfflineController.loadTimedSimulationFromPlanning() }
                TechButton { text: "载入文件"; onClicked: simDialog.open() }
                TechButton { text: OfflineController.simulationState.playing === true ? "暂停" : "播放"; onClicked: OfflineController.simulationState.playing === true ? OfflineController.simulationPause() : OfflineController.simulationPlay() }
                TechButton { text: "单步"; onClicked: OfflineController.simulationStep(Number(panel.stepText)) }
                TechButton { text: "关闭页面"; onClicked: OfflineController.simulationClose() }
            }
            RowLayout {
                spacing: 8 * UiMetrics.uiScale
                ParameterInput { paramLabel: "时间"; paramValue: panel.seekText; paramUnit: "s"; onValueChanged: panel.seekText = newValue }
                ParameterInput { paramLabel: "步长"; paramValue: panel.stepText; paramUnit: "s"; onValueChanged: panel.stepText = newValue }
                ParameterInput { paramLabel: "倍率"; paramValue: panel.rateText; paramUnit: "x"; onValueChanged: panel.rateText = newValue }
                TechButton { text: "定位"; onClicked: OfflineController.simulationSeek(Number(panel.seekText)) }
                TechButton { text: "设置倍率"; onClicked: OfflineController.simulationSetRate(Number(panel.rateText)) }
                TechButton { text: "前进"; onClicked: OfflineController.simulationAdvance(Number(panel.stepText)) }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Theme.textPrimary
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                text: "状态：" + OfflineController.simulationStatus
                      + "\n当前时间：" + (OfflineController.simulationState.frame ? Number(OfflineController.simulationState.frame.timeSec || 0).toFixed(3) : "--")
                      + " s · 段型：" + (OfflineController.simulationState.frame ? String(OfflineController.simulationState.frame.segmentLabel || "") : "--")
                      + " · 总工时：" + (OfflineController.simulationState.loaded === true
                          ? (OfflineController.simulationState.frame && OfflineController.simulationState.frame.durationSec !== undefined
                             ? Number(OfflineController.simulationState.frame.durationSec).toFixed(2) + " s" : "未知") : "--")
            }
            RowLayout {
                spacing: 8 * UiMetrics.uiScale
                Repeater {
                    model: OfflineController.simulationState.stages || []
                    delegate: Rectangle {
                        height: 24 * UiMetrics.uiScale
                        width: Math.max(48 * UiMetrics.uiScale, stageText.implicitWidth + 16 * UiMetrics.uiScale)
                        radius: Theme.radiusSmall * UiMetrics.uiScale
                        color: Theme.bgSlot
                        border.color: panel.stageColor(modelData.colorToken)
                        border.width: 1
                        Text {
                            id: stageText
                            anchors.centerIn: parent
                            text: modelData.label || modelData.type
                            color: panel.stageColor(modelData.colorToken)
                            font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                        }
                    }
                }
            }
            PanelSectionHeader { title: "最终预检问题" }
            Repeater {
                model: OfflineController.simulationState.preflightIssues || []
                delegate: TechButton {
                    Layout.fillWidth: true
                    text: (index === OfflineController.simulationState.selectedIssue ? "▶ " : "")
                          + (modelData.message || modelData.code || "预检问题")
                          + (modelData.axis ? " · " + modelData.axis : "")
                          + (modelData.constraint ? " · " + modelData.constraint : "")
                          + " · " + Number(modelData.timeStartSec || 0).toFixed(2) + " s"
                    onClicked: OfflineController.simulationSelectIssue(index)
                }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                text: "当前帧/预检状态：\n" + JSON.stringify(OfflineController.simulationState, null, 2)
            }
        }
    }
}
