import QtQuick 2.15
import QtQuick.Layouts 1.15

Rectangle {
    id: metricCard
    color: "transparent"
    radius: ((Theme.radiusMedium) * UiMetrics.uiScale)

    property string label: ""
    property string value: ""
    property string unit: ""

    implicitHeight: 64 * UiMetrics.uiScale
    implicitWidth: 160 * UiMetrics.uiScale

    // 霓虹光晕边框
    Rectangle {
        anchors.fill: parent
        radius: metricCard.radius + 2
        color: "transparent"
        border.color: Theme.accent
        border.width: 2 * UiMetrics.uiScale
        opacity: 0.14
    }

    // 渐变主体
    Rectangle {
        anchors.fill: parent
        radius: metricCard.radius
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#0A2440" }
            GradientStop { position: 1.0; color: "#051428" }
        }
        border.color: Theme.divider
        border.width: 1
    }

    ColumnLayout {
        anchors.centerIn: parent
        spacing: 2 * UiMetrics.uiScale

        Text {
            text: label
            color: Theme.textSecondary
            font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
            Layout.alignment: Qt.AlignHCenter
        }
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 4 * UiMetrics.uiScale
            Text {
                text: value
                color: Theme.textPrimary
                font.pixelSize: ((Theme.fontSizeLargeData) * UiMetrics.uiScale)
                font.bold: true
                style: Text.Sunken
                styleColor: "#4D00C8FF"
            }
            Text {
                visible: unit !== ""
                text: unit
                color: Theme.textSecondary
                font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                Layout.alignment: Qt.AlignBaseline
            }
        }
    }
}
