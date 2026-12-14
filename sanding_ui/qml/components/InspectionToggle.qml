import QtQuick 2.15
import QtQuick.Controls 2.15

CheckBox {
    id: control
    padding: 0
    spacing: Theme.space8 * UiMetrics.uiScale
    implicitHeight: Theme.heightControl * UiMetrics.uiScale
    indicator: Rectangle {
        x: 0; anchors.verticalCenter: parent.verticalCenter
        implicitWidth: 16 * UiMetrics.uiScale; implicitHeight: 16 * UiMetrics.uiScale
        color: Theme.bgSlot
        radius: Theme.radiusSmall * UiMetrics.uiScale
        border.color: control.enabled ? Theme.primaryCyanBorder : Theme.borderMuted
        Text { anchors.centerIn: parent; text: control.checked ? "✓" : ""; color: control.enabled ? Theme.primaryCyan : Theme.textDisabled; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale }
    }
    contentItem: Text {
        text: control.text
        leftPadding: control.indicator.width + control.spacing
        verticalAlignment: Text.AlignVCenter
        color: control.enabled ? Theme.textBody : Theme.textDisabled
        font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
    }
}
