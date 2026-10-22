import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

Rectangle {
    color: Theme.bgPanel1
    border.color: Theme.divider
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: ((12) * UiMetrics.uiScale)
        spacing: ((8) * UiMetrics.uiScale)
        Text {
            text: "操作流程"
            color: Theme.textPrimary
            font.bold: true
            font.pixelSize: ((18) * UiMetrics.uiScale)
        }
        Text {
            Layout.fillWidth: true
            text: "演示模式 · 未接入真实运动"
            wrapMode: Text.WordWrap
            color: Theme.statusWarning
            font.pixelSize: ((12) * UiMetrics.uiScale)
        }
        ListView {
            id: stepList
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: ((5) * UiMetrics.uiScale)
            model: WorkflowController.steps
            ScrollBar.vertical: ScrollBar {}
            delegate: ItemDelegate {
                padding: 6 * UiMetrics.uiScale
                width: stepList.width
                height: 50 * UiMetrics.uiScale
                enabled: modelData.available
                onClicked: WorkflowController.openStep(index)
                background: Rectangle {
                    radius: ((5) * UiMetrics.uiScale)
                    color: modelData.active ? Theme.bgPanel2 : "transparent"
                    border.color: modelData.active ? Theme.accent : Theme.divider
                }
                contentItem: RowLayout {
                    spacing: ((10) * UiMetrics.uiScale)
                    Rectangle {
                        Layout.preferredWidth: ((28) * UiMetrics.uiScale)
                        Layout.preferredHeight: width
                        radius: width / 2
                        color: modelData.done ? Theme.statusNormal : Theme.bgPanel2
                        border.color: modelData.active ? Theme.accent : Theme.divider
                        Text {
                            anchors.centerIn: parent
                            text: index + 1
                            color: Theme.textPrimary
                            font.pixelSize: ((14) * UiMetrics.uiScale)
                            font.bold: true
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: ((2) * UiMetrics.uiScale)
                        Text {
                            Layout.fillWidth: true
                            text: modelData.name
                            color: modelData.available ? Theme.textPrimary : Theme.textDisabled
                            font.pixelSize: ((14) * UiMetrics.uiScale)
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.fillWidth: true
                            text: modelData.status
                            color: modelData.active ? Theme.accent : Theme.textSecondary
                            font.pixelSize: ((11) * UiMetrics.uiScale)
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }
        Text {
            Layout.fillWidth: true
            text: WorkflowController.message
            color: Theme.textSecondary
            font.pixelSize: ((12) * UiMetrics.uiScale)
            wrapMode: Text.Wrap
        }
        RowLayout {
            Layout.fillWidth: true
            TechButton {
                objectName: "refreshWorkflow"
                text: "刷新状态"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                onClicked: WorkflowController.refresh()
            }
            TechButton {
                objectName: "backWorkflow"
                text: "回退一步"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                enabled: WorkflowController.canGoBack
                onClicked: WorkflowController.goBack()
            }
        }
        TechButton {
            objectName: "restartWorkflow"
            text: "重新开始"
            Layout.fillWidth: true
            enabled: !WorkflowController.busy
            onClicked: restartDialog.open()
        }
    }
    ConfirmDialog {
        id: restartDialog
        parent: Overlay.overlay
        dialogTitle: "重新开始流程"
        message: "将清除本轮步骤确认及轨迹，需要重新采集或加载点云。已保存文件会保留。"
        onAccepted: WorkflowController.restart()
    }
}
