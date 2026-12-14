import QtQuick 2.15
import QtQuick.Layouts 1.15

Rectangle {
    id: safetyBar
    objectName: "alarmBar"
    color: Theme.bgCanvas
    border.color: Theme.borderMuted
    border.width: 1

    property string alarmText: SafetyController.executionAllowed
                               ? "演示模式：安全输入为模拟，真实运动默认禁止"
                               : "执行已禁止：" + (SafetyController.safetyBlockReason.length > 0
                                                  ? SafetyController.safetyBlockReason
                                                  : "请检查安全输入、通信、力值和报警")
    property int alarmLevel: SafetyController.executionAllowed ? 1 : 2

    readonly property color levelColor: alarmLevel === 2 ? Theme.dangerRed : Theme.warningAmber

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.space16 * UiMetrics.uiScale
        anchors.rightMargin: Theme.space16 * UiMetrics.uiScale
        spacing: Theme.space12 * UiMetrics.uiScale

        Rectangle {
            Layout.preferredWidth: 8 * UiMetrics.uiScale
            Layout.preferredHeight: 8 * UiMetrics.uiScale
            Layout.alignment: Qt.AlignVCenter
            radius: width / 2
            color: safetyBar.levelColor
        }

        Text {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.alignment: Qt.AlignVCenter
            text: safetyBar.alarmText
            color: safetyBar.levelColor
            font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
            elide: Text.ElideRight
        }

        RowLayout {
            Layout.alignment: Qt.AlignVCenter
            spacing: Theme.space16 * UiMetrics.uiScale

            RowLayout {
                spacing: Theme.space4 * UiMetrics.uiScale
                Text {
                    text: "安全门"
                    color: Theme.textLabel
                    font.pixelSize: Theme.fontSizeUnit * UiMetrics.uiScale
                }
                Text {
                    text: SafetyController.safetyDoorClosed ? "● 已关闭" : "▲ 已打开"
                    color: SafetyController.safetyDoorClosed ? Theme.successGreen : Theme.warningAmber
                    font.bold: true
                    font.pixelSize: Theme.fontSizeUnit * UiMetrics.uiScale
                }
            }

            RowLayout {
                spacing: Theme.space4 * UiMetrics.uiScale
                Text {
                    text: "急停回路"
                    color: Theme.textLabel
                    font.pixelSize: Theme.fontSizeUnit * UiMetrics.uiScale
                }
                Text {
                    text: SafetyController.estopReleased ? "● 正常" : "✖ 已触发"
                    color: SafetyController.estopReleased ? Theme.successGreen : Theme.dangerRed
                    font.bold: true
                    font.pixelSize: Theme.fontSizeUnit * UiMetrics.uiScale
                }
            }

            RowLayout {
                visible: !rootWindow.narrowMode
                spacing: Theme.space4 * UiMetrics.uiScale
                Text {
                    text: "机器人通信"
                    color: Theme.textLabel
                    font.pixelSize: Theme.fontSizeUnit * UiMetrics.uiScale
                }
                Text {
                    text: MachineController.connected ? "● 已连接" : "▲ 未连接"
                    color: MachineController.connected ? Theme.successGreen : Theme.warningAmber
                    font.pixelSize: Theme.fontSizeUnit * UiMetrics.uiScale
                }
            }

            Text {
                visible: !rootWindow.narrowMode
                text: "安全等级  " + SafetyController.safetyLevelLabel
                color: SafetyController.executionAllowed ? Theme.textBody : Theme.dangerRed
                font.pixelSize: Theme.fontSizeUnit * UiMetrics.uiScale
            }
        }
    }
}
