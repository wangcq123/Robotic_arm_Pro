import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import "../components"

Item {
    ColumnLayout {
        anchors.fill: parent
        spacing: 12 * UiMetrics.uiScale

        PageHeader { title: "轨迹仿真"; subtitle: "SIMULATION" }

        TechCard {
            Layout.fillWidth: true
            Layout.fillHeight: true
            cardColorTop: Theme.bgCardTop
            cardColorBottom: Theme.bgCardBottom

            Text {
                anchors.centerIn: parent
                text: "机器人仿真显示区域 (MoveIt/Gazebo)"
                color: Theme.textDisabled
                font.pixelSize: ((Theme.fontSizeNormal) * UiMetrics.uiScale)
            }
        }

        Flow {
            Layout.fillWidth: true
            spacing: 8 * UiMetrics.uiScale
            MetricCard { label: "轨迹点数"; value: PlanningController.trajectoryPoints.toString(); unit: "" }
            MetricCard { label: "路径长度"; value: PlanningController.pathLengthM.toFixed(1); unit: "m" }
            MetricCard { label: "预计时间"; value: PlanningController.pathTimeKnown ? PlanningController.estimatedTimeSec.toFixed(0) : "--"; unit: PlanningController.pathTimeKnown ? "s" : "" }
        }

        Text {
            Layout.fillWidth: true
            text: PlanningController.pathPlanMode === "planned"
                  ? "当前为离线工件局部工艺路径预览（未定时不显示固定工时）；不含基座姿态、关节可达性、碰撞避障或真实下发。"
                  : "当前仅提供演示轨迹统计，尚未接入碰撞检测和运动仿真；打磨面/线几何与确认批次不转换为 TCP 路径。"
            color: Theme.statusWarning
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
        }
        TechButton {
            text: "确认演示预览"
            Layout.preferredWidth: ((180) * UiMetrics.uiScale)
            enabled: WorkflowController.currentStep === 4 && !WorkflowController.busy
            onClicked: previewDialog.open()
        }
    }
    ConfirmDialog {
        id: previewDialog
        parent: Overlay.overlay
        dialogTitle: "确认演示预览"
        message: "本操作仅确认演示轨迹统计，不代表真实碰撞检测通过；后续仅进行界面执行演示。"
        onAccepted: WorkflowController.confirmPreview()
    }
}
