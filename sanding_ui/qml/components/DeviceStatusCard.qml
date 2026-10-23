import QtQuick 2.15
import QtQuick.Layouts 1.15

Rectangle {
    id: statusCard
    color: "transparent"
    radius: ((Theme.radiusMedium) * UiMetrics.uiScale)

    property string deviceName: ""
    property string deviceState: "未连接"
    property int stateCode: 0 // 0=off, 1=normal, 2=warn, 3=fault
    property string iconText: "⌁"
    property string iconSource: ""

    readonly property color cardBorder: stateCode === 1 ? Theme.accent
                                        : stateCode === 3 ? Theme.statusFault
                                        : stateCode === 2 ? Theme.statusWarning
                                        : Theme.borderMuted

    implicitHeight: 94 * UiMetrics.uiScale
    implicitWidth: 205 * UiMetrics.uiScale

    // 渐变主体
    Rectangle {
        anchors.fill: parent
        radius: statusCard.radius
        gradient: Gradient {
            GradientStop { position: 0.0; color: Theme.bgCardTop }
            GradientStop { position: 1.0; color: Theme.bgCardBottom }
        }
        border.color: statusCard.cardBorder
        border.width: 1
    }

    // 顶部高光线
    Rectangle {
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        anchors.leftMargin: statusCard.radius + 4; anchors.rightMargin: statusCard.radius + 4
        height: 1
        color: statusCard.cardBorder
        opacity: 0.4
    }

    RowLayout {
        anchors.fill: parent
        anchors.margins: Theme.space12 * UiMetrics.uiScale

        // 图标区（发光，随卡片尺寸缩放）
        Rectangle {
            Layout.preferredHeight: Math.max(40 * UiMetrics.uiScale, statusCard.height * 0.66)
            Layout.preferredWidth: Math.min(Layout.preferredHeight, statusCard.width * 0.3)
            radius: 5 * UiMetrics.uiScale
            Layout.alignment: Qt.AlignVCenter
            color: Theme.bgCardBottom
            // 图标区光晕
            Rectangle {
                anchors.fill: parent
                radius: parent.radius
                color: statusCard.cardBorder
                opacity: 0.15
            }
            Rectangle {
                anchors.fill: parent
                anchors.margins: 4
                radius: parent.radius
                color: "transparent"
                border.color: statusCard.cardBorder
                border.width: 1
                opacity: 0.7
            }
            Image {
                visible: statusCard.iconSource !== ""
                anchors.centerIn: parent
                width: parent.width - 8 * UiMetrics.uiScale
                height: parent.height - 8 * UiMetrics.uiScale
                source: statusCard.iconSource
                fillMode: Image.PreserveAspectFit
                smooth: true
            }
            Text {
                visible: statusCard.iconSource === ""
                anchors.centerIn: parent
                text: statusCard.iconText
                color: statusCard.cardBorder
                font.pixelSize: ((28) * UiMetrics.uiScale)
                style: Text.Sunken
                styleColor: Theme.primaryCyanBorder
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4 * UiMetrics.uiScale

            Text {
                text: deviceName
                color: Theme.textPrimary
                font.pixelSize: Theme.fontSizeNormal * UiMetrics.uiScale
                font.bold: true
            }
            Text {
                text: "状态"
                color: Theme.textDisabled
                font.pixelSize: Theme.fontSizeUnit * UiMetrics.uiScale
            }
            // 状态点 + 状态文字
            RowLayout {
                spacing: 8 * UiMetrics.uiScale
                readonly property color dotColor: stateCode === 1 ? Theme.statusNormal
                                                : stateCode === 3 ? Theme.statusFault
                                                : stateCode === 2 ? Theme.statusWarning
                                                : Theme.textDisabled
                Item {
                    width: 10 * UiMetrics.uiScale; height: 10 * UiMetrics.uiScale
                    Layout.alignment: Qt.AlignVCenter
                    Rectangle {
                        anchors.fill: parent; radius: width / 2
                        color: parent.parent.dotColor; opacity: 0.30
                    }
                    Rectangle {
                        anchors.fill: parent; anchors.margins: 4 * UiMetrics.uiScale
                        radius: width / 2; color: parent.parent.dotColor
                    }
                }
                Text {
                    text: deviceState
                    color: parent.dotColor
                    font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                }
            }
        }
    }
}
