import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import "../components"

Item {
    ColumnLayout {
        anchors.fill: parent
        spacing: 12 * UiMetrics.uiScale

        PageHeader { title: "区域规划"; subtitle: "REGION PLANNING" }

        TechCard {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: 200 * UiMetrics.uiScale
            cardColorTop: Theme.bgCardTop
            cardColorBottom: Theme.bgCardBottom

            Text {
                anchors.centerIn: parent
                text: "点云/曲面/区域选择显示"
                color: Theme.textDisabled
                font.pixelSize: ((Theme.fontSizeNormal) * UiMetrics.uiScale)
            }
        }

        Flow {
            Layout.fillWidth: true
            spacing: 8 * UiMetrics.uiScale
            MetricCard { label: "区域面积"; value: "—"; unit: "m²" }
            MetricCard { label: "轨迹长度"; value: PlanningController.pathLengthM.toFixed(1); unit: "m" }
            MetricCard { label: "预计时间"; value: PlanningController.estimatedTimeSec.toFixed(0); unit: "s" }
        }

        RowLayout {
            spacing: 8 * UiMetrics.uiScale
            ParameterInput { paramLabel: "路径类型"; paramValue: "平行栅格"; paramUnit: "" }
            ParameterInput { paramLabel: "磨头直径"; paramValue: "80"; paramUnit: "mm" }
            ParameterInput { paramLabel: "重叠率"; paramValue: "35"; paramUnit: "%" }
        }

        Flow {
            Layout.fillWidth: true
            spacing: 8 * UiMetrics.uiScale
            TechButton {
                text: "确认区域"
                enabled: WorkflowController.currentStep === 2 && !WorkflowController.busy
                onClicked: WorkflowController.confirmRegion()
            }
            TechButton {
                text: "生成轨迹"
                Layout.preferredHeight: Theme.heightControlPrimary * UiMetrics.uiScale
                enabled: WorkflowController.currentStep === 3 && !WorkflowController.busy
                onClicked: WorkflowController.generateTrajectory()
            }
            TechButton {
                text: "进入仿真"
                enabled: WorkflowController.currentStep >= 4
                onClicked: WorkflowController.openStep(4)
                Layout.preferredHeight: Theme.heightControlPrimary * UiMetrics.uiScale
            }
        }
    }
}
