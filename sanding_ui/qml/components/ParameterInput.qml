import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

RowLayout {
    spacing: 8 * UiMetrics.uiScale

    property string paramLabel: ""
    property string paramValue: ""
    property string paramUnit: ""
    property real paramMin: 0
    property real paramMax: 100
    property bool editable: true

    signal valueChanged(string newValue)

    implicitHeight: 40 * UiMetrics.uiScale

    Text {
        text: paramLabel
        color: Theme.textSecondary
        font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
        Layout.preferredWidth: 80 * UiMetrics.uiScale
        Layout.alignment: Qt.AlignVCenter
    }

    TextField {
        id: inputField
        text: paramValue
        color: Theme.textPrimary
        font.pixelSize: ((Theme.fontSizeNormal) * UiMetrics.uiScale)
        readOnly: !editable
        Layout.fillWidth: true
        Layout.alignment: Qt.AlignVCenter

        background: Rectangle {
            id: inputBg
            color: Theme.bgPanel2
            radius: ((Theme.radiusSmall) * UiMetrics.uiScale)
            border.color: inputField.activeFocus ? Theme.accent : Theme.divider

            // 聚焦发光外框
            Rectangle {
                visible: inputField.activeFocus
                anchors.fill: parent
                anchors.margins: -2 * UiMetrics.uiScale
                radius: inputBg.radius + 2
                color: "transparent"
                border.color: Theme.accent
                border.width: 2 * UiMetrics.uiScale
                opacity: 0.35
            }
        }

        onEditingFinished: valueChanged(text)
    }

    Text {
        text: paramUnit
        color: Theme.textSecondary
        font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
        Layout.preferredWidth: 40 * UiMetrics.uiScale
        Layout.alignment: Qt.AlignVCenter
    }
}
