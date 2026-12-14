import QtQuick 2.15
import QtQuick.Layouts 1.15

// 分类比例条：标签 + 数值 + 单层比例条；数值未就绪时显示占位符
ColumnLayout {
    id: statBar
    property string label: ""
    property string value: "—"
    property real ratio: 0
    property bool available: false
    property color barColor: Theme.primaryCyan
    Layout.fillWidth: true
    spacing: Theme.space4 * UiMetrics.uiScale

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.space4 * UiMetrics.uiScale
        Text {
            Layout.fillWidth: true
            text: statBar.label
            elide: Text.ElideRight
            color: Theme.textLabel
            font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
        }
        Text {
            text: statBar.value
            color: Theme.textBody
            font.family: UiMetrics.fontFamilyMono
            font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
        }
    }
    Rectangle {
        Layout.fillWidth: true
        height: 4 * UiMetrics.uiScale
        radius: 2 * UiMetrics.uiScale
        color: Theme.bgSlot
        Rectangle {
            width: statBar.available ? parent.width * Math.max(0, Math.min(1, statBar.ratio)) : 0
            height: parent.height
            radius: parent.radius
            color: statBar.barColor
        }
    }
}
