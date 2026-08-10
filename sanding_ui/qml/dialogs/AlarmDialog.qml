import QtQuick 2.12
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.12
import "../components"

Dialog {
    id: alarmDialog
    modal: true
    title: "报警详情"

    property string alarmLevel: "WARNING"
    property string alarmCode: ""
    property string alarmTitle: ""
    property string alarmDetail: ""
    property string alarmSuggestion: ""

    x: (parent.width - width) / 2
    y: (parent.height - height) / 2
    width: 420 * UiMetrics.uiScale

    background: Rectangle {
        color: "transparent"
        radius: UiMetrics.scaled(Theme.radiusMedium) + 2

        // 霓虹光晕边框
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: "transparent"
            border.color: alarmLevel === "SEVERE" ? Theme.statusFault :
                          alarmLevel === "WARNING" ? Theme.statusWarning : Theme.accent
            border.width: 3 * UiMetrics.uiScale
            opacity: 0.30
        }
        // 渐变主体
        Rectangle {
            anchors.fill: parent
            anchors.margins: 2
            radius: UiMetrics.scaled(Theme.radiusMedium)
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#0A2844" }
                GradientStop { position: 1.0; color: "#041024" }
            }
            border.color: Theme.divider
            border.width: 1
        }
    }

    header: Text {
        text: alarmDialog.title
        color: Theme.textPrimary
        font.pixelSize: UiMetrics.scaled(Theme.fontSizeCardTitle)
        font.bold: true
        padding: 16 * UiMetrics.uiScale
        style: Text.Sunken
        styleColor: "#4D00C8FF"
    }

    contentItem: ColumnLayout {
        spacing: 8 * UiMetrics.uiScale

        // 发光状态条
        Rectangle {
            Layout.preferredHeight: 4 * UiMetrics.uiScale; Layout.fillWidth: true
            color: "transparent"
            Rectangle {
                anchors.fill: parent
                radius: 2
                color: alarmLevel === "SEVERE" ? Theme.statusFault :
                       alarmLevel === "WARNING" ? Theme.statusWarning : Theme.statusNormal
                opacity: 0.5
            }
            Rectangle {
                anchors.fill: parent
                anchors.margins: 1
                radius: 1
                color: alarmLevel === "SEVERE" ? Theme.statusFault :
                       alarmLevel === "WARNING" ? Theme.statusWarning : Theme.statusNormal
            }
        }
        Text { text: "代码：" + alarmCode; color: Theme.textPrimary; font.pixelSize: UiMetrics.scaled(Theme.fontSizeNormal); font.bold: true }
        Text { text: "内容：" + alarmDetail; color: Theme.textSecondary; font.pixelSize: UiMetrics.scaled(Theme.fontSizeSmall); wrapMode: Text.WordWrap; Layout.fillWidth: true }
        Text { text: "建议：" + alarmSuggestion; color: Theme.textSecondary; font.pixelSize: UiMetrics.scaled(Theme.fontSizeSmall); wrapMode: Text.WordWrap; Layout.fillWidth: true }

        TechButton {
            text: "确认"
            Layout.alignment: Qt.AlignRight
            buttonColor: alarmLevel === "SEVERE" ? Theme.statusFault :
                         alarmLevel === "WARNING" ? Theme.statusWarning : Theme.accent
            onClicked: { SafetyController.acknowledgeAlarm(alarmCode); alarmDialog.close() }
        }
    }
}
