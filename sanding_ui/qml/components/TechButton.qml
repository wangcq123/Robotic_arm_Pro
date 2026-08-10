import QtQuick 2.12
import QtQuick.Controls 2.5

// 渐变发光按钮：蓝青渐变填充 + 霓虹光晕描边 + 悬停提亮
Button {
    id: techButton

    property color buttonColor: Theme.accent
    property color buttonColor2: Theme.accentDeep
    property bool glow: true

    implicitHeight: 38 * UiMetrics.uiScale
    implicitWidth: 120 * UiMetrics.uiScale

    background: Rectangle {
        id: bg
        radius: UiMetrics.scaled(Theme.radiusSmall) + 2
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
            radius: UiMetrics.scaled(Theme.radiusSmall)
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
        font.pixelSize: UiMetrics.scaled(Theme.fontSizeButton)
        font.bold: true
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
}
