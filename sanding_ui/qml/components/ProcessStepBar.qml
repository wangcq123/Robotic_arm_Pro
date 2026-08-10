import QtQuick 2.12
import QtQuick.Layouts 1.12

RowLayout {
    spacing: 0

    property var steps: [
        "设备检查", "工件扫描", "区域确认",
        "轨迹生成", "仿真预检", "打磨执行", "保存结果"
    ]
    property int currentStep: -1

    implicitHeight: 78 * UiMetrics.uiScale

    Repeater {
        model: steps

        RowLayout {
            spacing: 0

            ColumnLayout {
                spacing: 7 * UiMetrics.uiScale
                // 步骤圆（发光环）
                Item {
                    width: 40 * UiMetrics.uiScale; height: 40 * UiMetrics.uiScale
                    Layout.alignment: Qt.AlignHCenter

                    // 当前步骤外发光环
                    Rectangle {
                        visible: index === currentStep
                        anchors.fill: parent
                        anchors.margins: -4 * UiMetrics.uiScale
                        radius: width / 2
                        color: "transparent"
                        border.color: Theme.accent
                        border.width: 3 * UiMetrics.uiScale
                        opacity: 0.35
                    }

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 1 * UiMetrics.uiScale
                        radius: width / 2
                        color: {
                            if (index < currentStep) return "#063B60"
                            if (index === currentStep) return "#0B4A7E"
                            return "#061426"
                        }
                        border.color: index <= currentStep ? Theme.accent : "#426A91"
                        border.width: index === currentStep ? 2 : 1

                        // 已完成/当前步骤渐变填充
                        Rectangle {
                            visible: index <= currentStep
                            anchors.fill: parent
                            anchors.margins: 2
                            radius: width / 2
                            gradient: Gradient {
                                GradientStop { position: 0.0; color: Theme.accentDeep }
                                GradientStop { position: 1.0; color: Theme.accent }
                            }
                            opacity: 0.85
                        }

                        Text {
                            anchors.centerIn: parent
                            text: index + 1
                            color: index <= currentStep ? "#FFFFFF" : Theme.textDisabled
                            font.pixelSize: UiMetrics.scaled(Theme.fontSizeSmall)
                            font.bold: index <= currentStep
                            style: index === currentStep ? Text.Sunken : Text.Normal
                            styleColor: index === currentStep ? "#B300C8FF" : "#00000000"
                        }
                    }
                }
                Text {
                    text: modelData
                    color: index <= currentStep ? Theme.textPrimary :
                           index === currentStep + 1 ? Theme.accent : Theme.textDisabled
                    font.pixelSize: UiMetrics.scaled(Theme.fontSizeSmall - 1)
                    Layout.alignment: Qt.AlignHCenter
                }
            }

            // 连接线（渐变发光）
            Rectangle {
                visible: index < steps.length - 1
                width: 34 * UiMetrics.uiScale; height: 2 * UiMetrics.uiScale
                color: "transparent"
                Layout.leftMargin: 6 * UiMetrics.uiScale
                Layout.rightMargin: 6 * UiMetrics.uiScale
                Layout.alignment: Qt.AlignVCenter

                Rectangle {
                    anchors.fill: parent
                    color: index < currentStep ? Theme.accent : Theme.divider
                    opacity: index < currentStep ? 0.9 : 0.6
                }
                Rectangle {
                    visible: index < currentStep
                    anchors.fill: parent
                    color: Theme.accent
                    opacity: 0.35
                }
            }
        }
    }
}
