import QtQuick 2.15
import QtQuick.Layouts 1.15

// 协议连接卡（公共面板）：只读展示连接状态、反馈、能力与禁止原因。
// 卡片本身不发起任何设备动作；动作按钮的可用性由外部绑定，点击仅转发信号。
Rectangle {
    id: card

    property string protocol: "RSI"
    property string stateText: "未连接"
    property bool connected: false
    property string feedbackText: "反馈：无"
    property string capabilityText: ""
    property string reason: ""
    property string actionText: "连接"
    property bool actionEnabled: false

    signal actionTriggered()

    color: Theme.bgSlot
    border.color: card.connected ? Theme.statusNormal : Theme.divider
    border.width: 1
    radius: ((Theme.radiusMedium) * UiMetrics.uiScale)
    // 固定高度：避免换行文本经 Layout 回传 implicitHeight 造成绑定循环。
    implicitHeight: 150 * UiMetrics.uiScale

    ColumnLayout {
        id: content
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 12 * UiMetrics.uiScale
        spacing: 8 * UiMetrics.uiScale

        RowLayout {
            Layout.fillWidth: true
            spacing: 8 * UiMetrics.uiScale

            Rectangle {
                Layout.alignment: Qt.AlignVCenter
                width: 10 * UiMetrics.uiScale
                height: width
                radius: width / 2
                color: card.connected ? Theme.statusNormal : Theme.textDisabled
            }

            Text {
                Layout.fillWidth: true
                text: card.protocol + " · " + card.stateText
                color: Theme.textPrimary
                font.bold: true
                elide: Text.ElideRight
                font.pixelSize: ((Theme.fontSizeCardTitle) * UiMetrics.uiScale)
            }

            TechButton {
                text: card.actionText
                enabled: card.actionEnabled
                implicitWidth: 84 * UiMetrics.uiScale
                implicitHeight: 30 * UiMetrics.uiScale
                onClicked: card.actionTriggered()
            }
        }

        Text {
            Layout.fillWidth: true
            text: card.feedbackText
            color: Theme.textSecondary
            elide: Text.ElideRight
            maximumLineCount: 1
            font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
        }

        Text {
            Layout.fillWidth: true
            visible: card.capabilityText.length > 0
            text: card.capabilityText
            color: Theme.textSecondary
            elide: Text.ElideRight
            maximumLineCount: 1
            font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
        }

        Text {
            Layout.fillWidth: true
            visible: card.reason.length > 0
            text: "禁止原因：" + card.reason
            color: Theme.statusWarning
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
        }
    }
}
