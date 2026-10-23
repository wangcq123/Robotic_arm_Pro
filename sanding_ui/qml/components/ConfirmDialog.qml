import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import "../components"

Dialog {
    id: confirmDialog
    modal: true

    property string dialogTitle: "确认操作"
    property string message: "是否执行此操作？"

    standardButtons: Dialog.Yes | Dialog.No

    x: (parent.width - width) / 2
    y: (parent.height - height) / 2
    width: 380 * UiMetrics.uiScale

    background: Rectangle {
        color: "transparent"
        radius: ((Theme.radiusMedium) * UiMetrics.uiScale) + 2

        // 霓虹光晕边框
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: "transparent"
            border.color: Theme.accent
            border.width: 3 * UiMetrics.uiScale
            opacity: 0.28
        }
        // 渐变主体
        Rectangle {
            anchors.fill: parent
            anchors.margins: 4
            radius: ((Theme.radiusMedium) * UiMetrics.uiScale)
            gradient: Gradient {
                GradientStop { position: 0.0; color: Theme.bgCardTop }
                GradientStop { position: 1.0; color: Theme.bgCardBottom }
            }
            border.color: Theme.divider
            border.width: 1
        }
    }

    header: Text {
        text: dialogTitle
        color: Theme.textPrimary
        font.pixelSize: ((Theme.fontSizeCardTitle) * UiMetrics.uiScale)
        font.bold: true
        padding: 16 * UiMetrics.uiScale
        style: Text.Sunken
        styleColor: Theme.primaryCyanBorder
    }

    contentItem: Text {
        text: message
        color: Theme.textSecondary
        font.pixelSize: ((Theme.fontSizeNormal) * UiMetrics.uiScale)
        wrapMode: Text.WordWrap
        padding: 16 * UiMetrics.uiScale
    }
}
