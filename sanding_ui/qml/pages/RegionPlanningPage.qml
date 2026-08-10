import QtQuick 2.12
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.12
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
            cardColorTop: "#0A2440"
            cardColorBottom: "#051428"

            Text {
                anchors.centerIn: parent
                text: "点云/曲面/区域选择显示"
                color: Theme.textDisabled
                font.pixelSize: UiMetrics.scaled(Theme.fontSizeNormal)
            }
        }

        Flow {
            Layout.fillWidth: true
            spacing: 8 * UiMetrics.uiScale
            MetricCard { label: "区域面积"; value: "0.46"; unit: "m²" }
            MetricCard { label: "轨迹长度"; value: "12.6"; unit: "m" }
            MetricCard { label: "预计时间"; value: "522"; unit: "s" }
        }

        RowLayout {
            spacing: 8 * UiMetrics.uiScale
            ParameterInput { paramLabel: "路径类型"; paramValue: "平行栅格"; paramUnit: "" }
            ParameterInput { paramLabel: "磨头直径"; paramValue: "80"; paramUnit: "mm" }
            ParameterInput { paramLabel: "重叠率"; paramValue: "35"; paramUnit: "%" }
        }

        RowLayout {
            spacing: 8 * UiMetrics.uiScale
            TechButton {
                text: "生成轨迹"
                Layout.preferredHeight: 36 * UiMetrics.uiScale
                onClicked: PlanningController.generateTrajectory()
            }
            TechButton {
                text: "进入仿真"
                Layout.preferredHeight: 36 * UiMetrics.uiScale
            }
            Item { Layout.fillWidth: true }
        }
    }
}
