import QtQuick 2.15
import QtQuick.Controls 2.15

// 点云参数输入框：绑定 PerceptionController.parameters，回车或失焦后提交并回读规范值。
Column {
    id: field
    property string paramKey: ""
    property string label: ""
    property int fieldWidth: 112
    spacing: Theme.space4 * UiMetrics.uiScale
    Text {
        text: field.label
        color: Theme.textSecondary
        font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
    }
    TextField {
        id: input
        width: field.fieldWidth * UiMetrics.uiScale
        height: Theme.heightControl * UiMetrics.uiScale
        text: String(PerceptionController.parameters[field.paramKey])
        color: Theme.textPrimary
        selectByMouse: true
        font.family: UiMetrics.fontFamilyMono
        font.pixelSize: Theme.fontSizeNormal * UiMetrics.uiScale
        topPadding: 0
        bottomPadding: 0
        verticalAlignment: TextInput.AlignVCenter
        background: Rectangle {
            color: Theme.bgSlot
            radius: Theme.radiusSmall * UiMetrics.uiScale
            border.color: input.activeFocus ? Theme.primaryCyan : Theme.borderMuted
        }
        onEditingFinished: {
            var p = {};
            p[field.paramKey] = text;
            PerceptionController.setParameters(p);
            text = String(PerceptionController.parameters[field.paramKey]);
        }
    }
}
