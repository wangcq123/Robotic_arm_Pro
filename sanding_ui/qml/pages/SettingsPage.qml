import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import "../components"

Item {
    ColumnLayout {
        anchors.fill: parent
        spacing: 12 * UiMetrics.uiScale

        PageHeader { title: "系统设置"; subtitle: "SETTINGS" }

        // 发光 TabBar
        Rectangle {
            Layout.fillWidth: true
            height: Theme.heightControl * UiMetrics.uiScale
            color: "transparent"
            radius: ((Theme.radiusMedium) * UiMetrics.uiScale)

            Rectangle {
                anchors.fill: parent
                radius: parent.radius
                gradient: Gradient {
                    GradientStop { position: 0.0; color: Theme.bgCardTop }
                    GradientStop { position: 1.0; color: Theme.bgCardBottom }
                }
                border.color: Theme.divider
                border.width: 1
            }

            TabBar {
                id: settingsTabs
                objectName: "settingsTabs"
                anchors.fill: parent
                anchors.margins: 4 * UiMetrics.uiScale
                background: Rectangle { color: "transparent" }

                TabButton { text: "设备" }
                TabButton { text: "显示" }
                TabButton { text: "日志" }
                TabButton { text: "工程适配" }
                TabButton { text: "驱动会话" }
                TabButton { text: "系统验收" }
            }
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: settingsTabs.currentIndex

            // Device
            Flickable {
                contentHeight: deviceCol.implicitHeight
                ScrollBar.vertical: ScrollBar {}
                ColumnLayout {
                    id: deviceCol; width: parent.width
                    spacing: 8 * UiMetrics.uiScale
                    ParameterInput { paramLabel: "KUKA IP"; paramValue: MachineController.ipAddress; paramUnit: "" }
                    ParameterInput { paramLabel: "端口"; paramValue: MachineController.port.toString(); paramUnit: "" }
                    ParameterInput { paramLabel: "相机设备"; paramValue: "M2600"; paramUnit: "" }
                    ParameterInput {
                        paramLabel: "相机 IP"
                        paramValue: CameraController.ipAddress
                        paramUnit: ""
                        onValueChanged: CameraController.ipAddress = newValue
                    }
                }
            }
            // Display
            Flickable {
                contentHeight: displayCol.implicitHeight
                ScrollBar.vertical: ScrollBar {}
                ColumnLayout {
                    id: displayCol; width: parent.width
                    spacing: 8 * UiMetrics.uiScale
                    ParameterInput { paramLabel: "主题"; paramValue: "深色"; paramUnit: "" }
                    ParameterInput { paramLabel: "缩放倍率"; paramValue: "1.0"; paramUnit: "" }
                }
            }
            // Log
            Flickable {
                contentHeight: logCol.implicitHeight
                ScrollBar.vertical: ScrollBar {}
                ColumnLayout {
                    id: logCol; width: parent.width
                    spacing: 8 * UiMetrics.uiScale
                    ParameterInput { paramLabel: "日志等级"; paramValue: Logger.logLevel; paramUnit: "" }
                    ParameterInput { paramLabel: "最大行数"; paramValue: Logger.maxLogLines.toString(); paramUnit: "" }
                }
            }
            EngineeringPanel {}
            DriverSessionPanel {}
            AcceptancePanel {}
        }
    }
}
