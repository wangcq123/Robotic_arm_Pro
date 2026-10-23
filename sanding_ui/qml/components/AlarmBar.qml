import QtQuick 2.15
import QtQuick.Layouts 1.15

Rectangle {
    color: "#020D1A"
    border.color: Theme.divider
    border.width: 1

    property string alarmText: SafetyController.executionAllowed
                               ? "演示模式：安全输入为模拟，未进行硬件验收"
                               : "执行已禁止：" + (SafetyController.safetyBlockReason.length > 0
                                                  ? SafetyController.safetyBlockReason
                                                  : "请检查安全输入、通信、力值和报警")
    property int alarmLevel: SafetyController.executionAllowed ? 1 : 2 // 演示提示 / 联锁阻断

    readonly property color levelColor: alarmLevel === 2 ? Theme.statusFault :
                                        alarmLevel === 1 ? Theme.statusWarning : Theme.statusNormal

    // 顶部渐变发光分隔线
    Rectangle {
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        height: 1
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#00000000" }
            GradientStop { position: 0.5; color: "#3300C8FF" }
            GradientStop { position: 1.0; color: "#00000000" }
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 16 * UiMetrics.uiScale
        anchors.rightMargin: 16 * UiMetrics.uiScale

        // 发光状态点
        Item {
            width: 14 * UiMetrics.uiScale; height: 14 * UiMetrics.uiScale
            Layout.alignment: Qt.AlignVCenter
            Rectangle {
                anchors.fill: parent
                radius: width / 2
                color: levelColor
                opacity: 0.30
            }
            Rectangle {
                anchors.fill: parent
                anchors.margins: 2 * UiMetrics.uiScale
                radius: width / 2
                color: levelColor
            }
        }

        Text {
            text: alarmText
            color: levelColor
            font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignVCenter
            elide: Text.ElideRight
        }

        // ── 右侧系统状态指示（参考科技感界面底栏）──
        RowLayout {
            spacing: 18 * UiMetrics.uiScale
            Layout.alignment: Qt.AlignVCenter

            // 网络
            RowLayout {
                spacing: 6 * UiMetrics.uiScale
                Text { text: "网络"; color: Theme.textSecondary; font.pixelSize: ((12) * UiMetrics.uiScale) }
                Text {
                    text: "▂▄▆"
                    color: Theme.statusNormal
                    font.pixelSize: ((12) * UiMetrics.uiScale)
                    style: Text.Sunken; styleColor: "#6627E59A"
                }
            }
            // 存储
            RowLayout {
                spacing: 6 * UiMetrics.uiScale
                Text { text: "存储"; color: Theme.textSecondary; font.pixelSize: ((12) * UiMetrics.uiScale) }
                Rectangle {
                    width: 10 * UiMetrics.uiScale; height: 10 * UiMetrics.uiScale
                    radius: 2 * UiMetrics.uiScale; color: Theme.statusNormal
                    Layout.alignment: Qt.AlignVCenter
                }
                Text { text: "98%"; color: Theme.textSecondary; font.pixelSize: ((12) * UiMetrics.uiScale) }
            }
            // PLC
            RowLayout {
                spacing: 6 * UiMetrics.uiScale
                Text { text: "PLC"; color: Theme.textSecondary; font.pixelSize: ((12) * UiMetrics.uiScale) }
                Rectangle {
                    width: 9 * UiMetrics.uiScale; height: 9 * UiMetrics.uiScale
                    radius: width / 2; color: Theme.statusNormal
                    Layout.alignment: Qt.AlignVCenter
                }
            }
            // 安全等级
            RowLayout {
                spacing: 6 * UiMetrics.uiScale
                Text { text: "安全等级"; color: Theme.textSecondary; font.pixelSize: ((12) * UiMetrics.uiScale) }
                Text {
                    text: "⛨"
                    color: Theme.statusWarning
                    font.pixelSize: ((13) * UiMetrics.uiScale)
                    style: Text.Sunken; styleColor: "#66F2B84B"
                }
                Text { text: SafetyController.safetyLevelLabel; color: Theme.textSecondary; font.pixelSize: ((12) * UiMetrics.uiScale) }
            }
        }
    }
}
