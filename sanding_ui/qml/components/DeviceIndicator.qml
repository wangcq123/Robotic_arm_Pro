import QtQuick 2.15

Row {
    spacing: 8 * UiMetrics.uiScale
    property string label: ""
    property int status: 0

    // 发光状态点（双层：外层光晕 + 内层实心）
    Item {
        width: 14 * UiMetrics.uiScale; height: 14 * UiMetrics.uiScale
        anchors.verticalCenter: parent.verticalCenter

        Rectangle {
            anchors.fill: parent
            radius: width / 2
            color: {
                switch(status) {
                    case 1: return Theme.statusNormal
                    case 2: return Theme.statusWarning
                    case 3: return Theme.statusFault
                    default: return Theme.statusIdle
                }
            }
            opacity: 0.30
        }
        Rectangle {
            anchors.fill: parent
            anchors.margins: 4 * UiMetrics.uiScale
            radius: width / 2
            color: {
                switch(status) {
                    case 1: return Theme.statusNormal
                    case 2: return Theme.statusWarning
                    case 3: return Theme.statusFault
                    default: return Theme.statusIdle
                }
            }
            border.color: {
                switch(status) {
                    case 1: return Theme.successGreen
                    case 2: return Theme.warningAmber
                    case 3: return Theme.dangerRed
                    default: return Theme.textLabel
                }
            }
            border.width: 1
        }
    }
    Text {
        text: label
        color: Theme.textSecondary
        font.pixelSize: ((Theme.fontSizeSmall - 1) * UiMetrics.uiScale)
        anchors.verticalCenter: parent.verticalCenter
    }
}
