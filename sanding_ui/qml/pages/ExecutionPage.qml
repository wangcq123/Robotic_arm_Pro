import QtQuick 2.12
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.12
import "../components"

Item {
    ColumnLayout {
        anchors.fill: parent
        spacing: 12 * UiMetrics.uiScale

        PageHeader { title: "打磨执行"; subtitle: "EXECUTION" }

        TechCard {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: 200 * UiMetrics.uiScale
            cardColorTop: "#0A2440"
            cardColorBottom: "#051428"

            Text {
                anchors.centerIn: parent
                text: "实时机器人姿态"
                color: Theme.textDisabled
                font.pixelSize: UiMetrics.scaled(Theme.fontSizeNormal)
            }
        }

        Flow {
            Layout.fillWidth: true
            spacing: 8 * UiMetrics.uiScale

            MetricCard { label: "进度"; value: ExecutionController.progressPercent + "%"; unit: "" }
            MetricCard { label: "已运行"; value: ExecutionController.elapsedTimeSec.toFixed(0); unit: "s" }
            MetricCard {
                label: "当前力"
                value: ForceController.currentForceZ.toFixed(1)
                unit: "N"
            }
            MetricCard { label: "主轴转速"; value: "6000"; unit: "rpm" }
        }

        ForceChart {
            Layout.fillWidth: true
            Layout.preferredHeight: 120 * UiMetrics.uiScale
        }

        RowLayout {
            spacing: 8 * UiMetrics.uiScale
            TechButton {
                text: "开始打磨"
                Layout.preferredHeight: 40 * UiMetrics.uiScale
                onClicked: ExecutionController.startExecution()
            }
            TechButton {
                text: "暂停"
                buttonColor: "#2E6DA4"
                buttonColor2: "#1B4A78"
                Layout.preferredHeight: 40 * UiMetrics.uiScale
                onClicked: ExecutionController.pauseExecution()
            }
            TechButton {
                text: "安全退刀"
                buttonColor: Theme.statusWarning
                buttonColor2: "#B8860B"
                Layout.preferredHeight: 40 * UiMetrics.uiScale
                onClicked: ExecutionController.safeRetract()
            }
            TechButton {
                text: "停止"
                buttonColor: Theme.statusFault
                buttonColor2: "#B03030"
                Layout.preferredHeight: 40 * UiMetrics.uiScale
                onClicked: ExecutionController.stopExecution()
            }
            Item { Layout.fillWidth: true }
        }
    }
}
