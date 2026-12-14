import QtQuick 2.15
import QtQuick.Controls 2.15

// 标准按钮：单层填充 + 1px 边框；高度由令牌决定（32 / 36）
Button {
    id: techButton

    property color buttonColor: Theme.primaryBlue
    property color buttonColor2: Theme.primaryBlue
    property bool glow: false
    property bool primary: false

    opacity: enabled ? 1 : 0.4
    hoverEnabled: true

    implicitHeight: (primary ? Theme.heightControlPrimary : Theme.heightControl)
                    * UiMetrics.uiScale
    implicitWidth: 120 * UiMetrics.uiScale

    background: Rectangle {
        radius: ((Theme.radiusSmall) * UiMetrics.uiScale)
        color: "transparent"
        gradient: Gradient {
            GradientStop {
                position: 0.0
                color: Qt.rgba(techButton.buttonColor.r, techButton.buttonColor.g,
                               techButton.buttonColor.b,
                               techButton.primary ? (techButton.pressed ? 0.72 : (techButton.hovered ? 0.92 : 0.82))
                                                  : (techButton.pressed ? 0.28 : (techButton.hovered ? 0.22 : 0.14)))
            }
            GradientStop {
                position: 1.0
                color: Qt.rgba(techButton.buttonColor2.r, techButton.buttonColor2.g,
                               techButton.buttonColor2.b,
                               techButton.pressed ? 0.14 : 0.08)
            }
        }
        border.color: Qt.rgba(techButton.buttonColor.r, techButton.buttonColor.g,
                              techButton.buttonColor.b,
                              techButton.enabled ? 0.55 : 0.25)
        border.width: 1
    }

    contentItem: Text {
        text: techButton.text
        color: techButton.enabled ? Theme.textTitle : Theme.textUnit
        font.pixelSize: Theme.fontSizeButton * UiMetrics.uiScale
        font.bold: techButton.primary || techButton.hovered
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        leftPadding: Theme.space12 * UiMetrics.uiScale
        rightPadding: Theme.space12 * UiMetrics.uiScale
    }
}
