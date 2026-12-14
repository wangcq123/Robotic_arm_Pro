import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

ColumnLayout {
    id: field
    property string paramKey
    property string label
    property int stage: 0
    property bool preprocessing: false
    property bool invalid: false
    property var values: preprocessing ? PerceptionController.parameters : PerceptionController.inspectionParameters
    spacing: Theme.space4 * UiMetrics.uiScale
    Text { Layout.fillWidth: true; text: field.label; color: Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale; wrapMode: Text.Wrap }
    TextField {
        id: input
        objectName: "inspectionField_" + field.paramKey
        Layout.fillWidth: true
        implicitHeight: Theme.heightControl * UiMetrics.uiScale
        text: String(field.values[field.paramKey])
        color: Theme.textPrimary
        selectByMouse: true
        font.family: UiMetrics.fontFamilyMono
        font.pixelSize: Theme.fontSizeNormal * UiMetrics.uiScale
        topPadding: 0; bottomPadding: 0
        verticalAlignment: TextInput.AlignVCenter
        background: Rectangle { color: Theme.bgSlot; radius: Theme.radiusSmall * UiMetrics.uiScale; border.color: field.invalid ? Theme.statusWarning : input.activeFocus ? Theme.primaryCyan : Theme.borderMuted }
        onEditingFinished: {
            var values = {}; values[field.paramKey] = text
            field.invalid = !(field.preprocessing ? PerceptionController.setParameters(values) : PerceptionController.setStageParameters(field.stage, values))
            if (!field.invalid) text = String(field.values[field.paramKey])
        }
    }
    Text { Layout.fillWidth: true; visible: field.invalid; text: "参数无效，请检查范围与上下界"; wrapMode: Text.Wrap; color: Theme.statusWarning; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale }
}
