import QtQuick 2.15
import QtQuick.Layouts 1.15

Rectangle {
    id: statusCard
    color: Theme.bgCardTop
    radius: Theme.radiusMedium * UiMetrics.uiScale
    border.color: stateCode === 3 ? Theme.dangerRedBorder
                  : stateCode === 1 ? Theme.borderMuted : Theme.warningAmberBorder
    border.width: 1

    property string deviceName: ""
    property string deviceState: "未连接"
    property int stateCode: 0
    property string iconText: "⌁"
    property string iconSource: ""
    property var metrics: []

    readonly property color stateColor: stateCode === 1 ? Theme.successGreen
                                        : stateCode === 3 ? Theme.dangerRed : Theme.warningAmber

    implicitHeight: 128 * UiMetrics.uiScale
    implicitWidth: 200 * UiMetrics.uiScale

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space12 * UiMetrics.uiScale
        spacing: Theme.space8 * UiMetrics.uiScale

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space8 * UiMetrics.uiScale

            Rectangle {
                Layout.preferredWidth: 24 * UiMetrics.uiScale
                Layout.preferredHeight: 24 * UiMetrics.uiScale
                Layout.alignment: Qt.AlignVCenter
                radius: Theme.radiusSmall * UiMetrics.uiScale
                color: Theme.bgElevated

                Image {
                    visible: statusCard.iconSource !== ""
                    anchors.fill: parent
                    anchors.margins: Theme.space4 * UiMetrics.uiScale
                    source: statusCard.iconSource
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                }
                Text {
                    visible: statusCard.iconSource === ""
                    anchors.centerIn: parent
                    text: statusCard.iconText
                    color: statusCard.stateColor
                    font.pixelSize: 20 * UiMetrics.uiScale
                }
            }

            Text {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: statusCard.deviceName
                color: Theme.textTitle
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                font.bold: true
                elide: Text.ElideRight
            }

            Rectangle {
                Layout.preferredWidth: 64 * UiMetrics.uiScale
                Layout.preferredHeight: 24 * UiMetrics.uiScale
                Layout.alignment: Qt.AlignVCenter
                radius: height / 2
                color: Qt.rgba(statusCard.stateColor.r, statusCard.stateColor.g,
                               statusCard.stateColor.b, 0.15)
                border.color: statusCard.stateColor
                border.width: 1

                Text {
                    anchors.centerIn: parent
                    width: parent.width - Theme.space8 * UiMetrics.uiScale
                    text: (statusCard.stateCode === 1 ? "● " : statusCard.stateCode === 3 ? "✖ " : "▲ ")
                          + statusCard.deviceState
                    color: statusCard.stateColor
                    font.bold: true
                    font.pixelSize: Theme.fontSizeUnit * UiMetrics.uiScale
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideRight
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.borderMuted
        }

        GridLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            columns: 2
            rowSpacing: Theme.space8 * UiMetrics.uiScale
            columnSpacing: Theme.space12 * UiMetrics.uiScale

            Repeater {
                model: statusCard.metrics

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.alignment: Qt.AlignVCenter
                    spacing: 0

                    Text {
                        Layout.fillWidth: true
                        text: modelData.label
                        color: Theme.textLabel
                        font.pixelSize: Theme.fontSizeUnit * UiMetrics.uiScale
                        elide: Text.ElideRight
                    }
                    Text {
                        Layout.fillWidth: true
                        text: modelData.value
                        color: Theme.textBody
                        font.family: UiMetrics.fontFamilyMono
                        font.bold: true
                        font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                        elide: Text.ElideRight
                    }
                }
            }
        }
    }
}
