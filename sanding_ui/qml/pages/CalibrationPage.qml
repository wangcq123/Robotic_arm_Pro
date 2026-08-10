import QtQuick 2.12
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.12
import "../components"

Item {
    id: calibrationPage
    property bool sceneActivated: false

    Component.onCompleted: {
        if (visible)
            sceneActivated = true
    }
    onVisibleChanged: {
        if (visible)
            sceneActivated = true
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 12 * UiMetrics.uiScale

        PageHeader { title: "设备标定"; subtitle: "CALIBRATION" }

        Flow {
            Layout.fillWidth: true
            spacing: 8 * UiMetrics.uiScale
            MetricCard { label: "手眼标定"; value: "0.32"; unit: "mm" }
            MetricCard { label: "TCP标定"; value: "0.15"; unit: "mm" }
            MetricCard { label: "力传感器"; value: "已清零"; unit: "" }
        }

        TechCard {
            Layout.fillWidth: true
            Layout.fillHeight: true
            cardColorTop: "#0A2440"
            cardColorBottom: "#051428"
            clip: true

            Loader {
                anchors.fill: parent
                anchors.margins: 2
                // 首次进入页面后保持 Scene3D 实例，避免 Qt 5.12 在页面切换时
                // 销毁 OpenGL 资源却无法重新取得上下文。
                active: calibrationPage.sceneActivated && width > 1 && height > 1
                asynchronous: false
                sourceComponent: Component { Robot3DView { } }
            }
        }

        RowLayout {
            spacing: 8 * UiMetrics.uiScale
            TechButton { text: "手眼标定"; Layout.preferredWidth: 110 * UiMetrics.uiScale; Layout.preferredHeight: 36 * UiMetrics.uiScale }
            TechButton { text: "TCP标定"; Layout.preferredWidth: 110 * UiMetrics.uiScale; Layout.preferredHeight: 36 * UiMetrics.uiScale }
            Item { Layout.fillWidth: true }
        }
    }
}
