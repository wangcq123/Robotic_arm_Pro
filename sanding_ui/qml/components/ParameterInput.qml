import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// 参数行：标签 + 内凹数值槽；标准高度 32，同一行严格等高
RowLayout {
    id: parameterInput
    spacing: Theme.space8 * UiMetrics.uiScale

    property string paramLabel: ""
    property string paramValue: ""
    property string paramUnit: ""
    property real paramMin: 0
    property real paramMax: 100
    property bool editable: true

    signal valueChanged(string newValue)

    implicitHeight: Theme.heightControl * UiMetrics.uiScale

    Text {
        text: parameterInput.paramLabel
        color: Theme.textLabel
        font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
        Layout.preferredWidth: 96 * UiMetrics.uiScale
        Layout.alignment: Qt.AlignVCenter
        elide: Text.ElideRight
    }

    TextField {
        id: inputField
        text: parameterInput.paramValue
        color: Theme.textBody
        font.family: UiMetrics.fontFamilyMono
        font.pixelSize: Theme.fontSizeNormal * UiMetrics.uiScale
        readOnly: !parameterInput.editable
        Layout.fillWidth: true
        Layout.preferredHeight: Theme.heightControl * UiMetrics.uiScale
        Layout.alignment: Qt.AlignVCenter
        verticalAlignment: TextInput.AlignVCenter
        leftPadding: Theme.space8 * UiMetrics.uiScale
        rightPadding: Theme.space8 * UiMetrics.uiScale
        topPadding: 0
        bottomPadding: 0
        selectByMouse: true

        background: Rectangle {
            color: Theme.bgSlot
            radius: ((Theme.radiusSmall) * UiMetrics.uiScale)
            border.color: inputField.activeFocus ? Theme.primaryCyan : Theme.borderMuted
            border.width: 1
        }

        onTextChanged: {
            if (parameterInput.editable)
                parameterInput.valueChanged(text)
        }
    }

    Text {
        text: parameterInput.paramUnit
        color: Theme.textUnit
        font.family: UiMetrics.fontFamilyMono
        font.pixelSize: Theme.fontSizeUnit * UiMetrics.uiScale
        Layout.alignment: Qt.AlignVCenter
        Layout.preferredWidth: 32 * UiMetrics.uiScale
    }
}
