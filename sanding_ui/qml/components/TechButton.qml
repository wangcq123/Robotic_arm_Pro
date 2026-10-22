import QtQuick 2.15
import QtQuick.Controls 2.15

// 渐变发光按钮：蓝青渐变填充 + 霓虹光晕描边 + 悬停提亮
Button {
    id: techButton

    property color buttonColor: Theme.accent
    property color buttonColor2: Theme.accentDeep
    property bool glow: true

    opacity: enabled ? 1 : 0.4

    implicitHeight: 38 * UiMetrics.uiScale
    implicitWidth: 120 * UiMetrics.uiScale

    background: Rectangle {
        id: bg
        radius: ((Theme.radiusSmall) * UiMetrics.uiScale) + 2
        color: "transparent"

        // 外层霓虹光晕
        Rectangle {
            anchors.fill: parent
            radius: bg.radius
            color: "transparent"
            border.color: techButton.buttonColor
            border.width: 2 * UiMetrics.uiScale
            opacity: techButton.glow ? (techButton.hovered ? 0.5 : 0.28)
                                     : (techButton.hovered ? 0.3 : 0)
        }

        // 渐变主体
        Rectangle {
            anchors.fill: parent
            anchors.margins: 2 * UiMetrics.uiScale
            radius: ((Theme.radiusSmall) * UiMetrics.uiScale)
            gradient: Gradient {
                GradientStop {
                    position: 0.0
                    color: techButton.hovered
                           ? Qt.lighter(techButton.buttonColor, 1.18)
                           : techButton.buttonColor
                }
                GradientStop {
                    position: 1.0
                    color: techButton.pressed
                           ? Qt.darker(techButton.buttonColor2, 1.25)
                           : techButton.buttonColor2
                }
            }
            border.color: Qt.lighter(techButton.buttonColor, 1.35)
            border.width: 1
        }
    }

    contentItem: Text {
        text: techButton.text
        color: "#FFFFFF"
        font.pixelSize: ((Theme.fontSizeButton) * UiMetrics.uiScale)
        font.bold: true
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
}
