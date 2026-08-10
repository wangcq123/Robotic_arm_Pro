import QtQuick 2.12
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.12
import "../components"

Item {
    ColumnLayout {
        anchors.fill: parent
        spacing: 12 * UiMetrics.uiScale

        PageHeader { title: "轨迹仿真"; subtitle: "SIMULATION" }

        TechCard {
            Layout.fillWidth: true
            Layout.fillHeight: true
            cardColorTop: "#0A2440"
            cardColorBottom: "#051428"

            Text {
                anchors.centerIn: parent
                text: "机器人仿真显示区域 (MoveIt/Gazebo)"
                color: Theme.textDisabled
                font.pixelSize: UiMetrics.scaled(Theme.fontSizeNormal)
            }
        }

        Flow {
            Layout.fillWidth: true
            spacing: 8 * UiMetrics.uiScale
            MetricCard { label: "轨迹点数"; value: PlanningController.trajectoryPoints.toString(); unit: "" }
            MetricCard { label: "路径长度"; value: PlanningController.pathLengthM.toFixed(1); unit: "m" }
            MetricCard { label: "预计时间"; value: PlanningController.estimatedTimeSec.toFixed(0); unit: "s" }
        }

        RowLayout {
            spacing: 8 * UiMetrics.uiScale
            TechButton { text: "⏮"; Layout.preferredHeight: 36 * UiMetrics.uiScale; Layout.preferredWidth: 56 * UiMetrics.uiScale }
            TechButton { text: "▶";  Layout.preferredHeight: 36 * UiMetrics.uiScale; Layout.preferredWidth: 56 * UiMetrics.uiScale }
            TechButton { text: "⏸";  Layout.preferredHeight: 36 * UiMetrics.uiScale; Layout.preferredWidth: 56 * UiMetrics.uiScale }
            TechButton { text: "⏭"; Layout.preferredHeight: 36 * UiMetrics.uiScale; Layout.preferredWidth: 56 * UiMetrics.uiScale }
            Item { Layout.fillWidth: true }
        }
    }
}
