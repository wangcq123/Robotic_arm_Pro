import QtQuick 2.15
import QtQuick.Layouts 1.15

// 指标卡：单层边框 + 背景层级；数值使用等宽字体与固定宽度，避免刷新抖动
Rectangle {
    id: metricCard
    color: "transparent"
    radius: ((Theme.radiusMedium) * UiMetrics.uiScale)

    property string label: ""
    property string value: ""
    property string unit: ""
    property color valueColor: Theme.primaryCyan
    property bool numeric: true

    implicitHeight: 64 * UiMetrics.uiScale
    implicitWidth: 160 * UiMetrics.uiScale

    Rectangle {
        anchors.fill: parent
        radius: metricCard.radius
        gradient: Gradient {
            GradientStop { position: 0.0; color: Theme.bgCardTop }
            GradientStop { position: 1.0; color: Theme.bgCardBottom }
        }
        border.color: Theme.borderMuted
        border.width: 1
    }

    TextMetrics {
        id: valueMetrics
        font.family: UiMetrics.fontFamilyMono
        font.pixelSize: Theme.fontSizeMetric * UiMetrics.uiScale
        font.bold: true
        text: "000000.0"
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space12 * UiMetrics.uiScale
        spacing: Theme.space4 * UiMetrics.uiScale

        Text {
            text: metricCard.label
            color: Theme.textLabel
            font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
            Layout.alignment: Qt.AlignHCenter
            elide: Text.ElideRight
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: Theme.space4 * UiMetrics.uiScale

            Text {
                id: valueText
                text: metricCard.value
                color: metricCard.valueColor
                font.family: UiMetrics.fontFamilyMono
                font.pixelSize: Theme.fontSizeMetric * UiMetrics.uiScale
                font.bold: true
                Layout.preferredWidth: metricCard.numeric ? valueMetrics.width : valueText.implicitWidth
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideRight
            }
            Text {
                text: metricCard.unit
                color: Theme.textUnit
                font.family: UiMetrics.fontFamilyMono
                font.pixelSize: Theme.fontSizeUnit * UiMetrics.uiScale
                Layout.alignment: Qt.AlignBaseline
            }
        }
    }
}
