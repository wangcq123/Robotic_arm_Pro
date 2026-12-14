import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

Rectangle {
    id: stepBar
    color: Theme.bgCardTop
    border.color: Theme.borderMuted
    border.width: 1
    radius: Theme.radiusMedium * UiMetrics.uiScale

    property var stepEntries: WorkflowController.steps

    Row {
        anchors.fill: parent
        anchors.leftMargin: Theme.space12 * UiMetrics.uiScale
        anchors.rightMargin: Theme.space12 * UiMetrics.uiScale
        spacing: Theme.space8 * UiMetrics.uiScale

        ColumnLayout {
            id: stepTitle
            width: 88 * UiMetrics.uiScale
            spacing: Theme.space4 * UiMetrics.uiScale

            Text {
                text: "免示教向导"
                color: Theme.textTitle
                font.bold: true
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
            }
            Text {
                text: "演示 · 非真实运动"
                color: Theme.warningAmber
                font.pixelSize: Theme.fontSizeUnit * UiMetrics.uiScale
                elide: Text.ElideRight
                Layout.fillWidth: true
            }
        }

        Item {
            id: stepItems
            width: Math.max(0, parent.width - stepTitle.width - stepActions.width - 2 * parent.spacing)
            height: parent.height
            clip: true

            Repeater {
                id: stepRepeater
                objectName: "workflowStepRepeater"
                model: 7

                delegate: Item {
                    objectName: "workflowStep"
                    readonly property var stepEntry: stepBar.stepEntries[index]
                    x: index * width
                    width: stepItems.width / Math.max(1, stepRepeater.count)
                    height: stepItems.height

                    ItemDelegate {
                        id: stepDelegate
                        anchors.left: parent.left
                        anchors.top: parent.top
                        width: parent.width - (index < stepRepeater.count - 1 ? 12 * UiMetrics.uiScale : 0)
                        height: parent.height
                        padding: 0
                        enabled: stepEntry.available
                        hoverEnabled: true
                        onClicked: WorkflowController.openStep(index)

                        background: Rectangle {
                            radius: Theme.radiusSmall * UiMetrics.uiScale
                            color: stepEntry.active ? Theme.primaryCyanSoft
                                   : stepDelegate.hovered ? Theme.bgElevated : "transparent"
                            border.color: stepEntry.active ? Theme.primaryCyanBorder : "transparent"
                            border.width: 1
                        }

                        contentItem: RowLayout {
                            spacing: Theme.space4 * UiMetrics.uiScale

                            Rectangle {
                                Layout.preferredWidth: 24 * UiMetrics.uiScale
                                Layout.preferredHeight: 24 * UiMetrics.uiScale
                                Layout.alignment: Qt.AlignVCenter
                                radius: width / 2
                                color: stepEntry.done ? Theme.successGreenSoft
                                       : stepEntry.active ? Theme.primaryBlue : Theme.bgElevated
                                border.color: stepEntry.done ? Theme.successGreen
                                              : stepEntry.active ? Theme.primaryCyan : Theme.borderMuted
                                border.width: 1

                                Text {
                                    anchors.centerIn: parent
                                    text: stepEntry.done ? "✓" : index + 1
                                    color: stepEntry.done ? Theme.successGreen : Theme.textTitle
                                    font.family: UiMetrics.fontFamilyMono
                                    font.bold: true
                                    font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 0
                                visible: !rootWindow.narrowMode

                                Text {
                                    Layout.fillWidth: true
                                    text: stepEntry.name
                                    color: stepEntry.available ? Theme.textTitle : Theme.textUnit
                                    font.bold: stepEntry.active
                                    font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                                    elide: Text.ElideRight
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: stepEntry.status
                                    color: stepEntry.active ? Theme.primaryCyan : Theme.textLabel
                                    font.pixelSize: Theme.fontSizeUnit * UiMetrics.uiScale
                                    elide: Text.ElideRight
                                }
                            }
                        }
                    }

                    Rectangle {
                        visible: index < stepRepeater.count - 1
                        anchors.right: parent.right
                        anchors.rightMargin: Theme.space4 * UiMetrics.uiScale
                        anchors.verticalCenter: parent.verticalCenter
                        width: Theme.space4 * UiMetrics.uiScale
                        height: 1
                        color: stepEntry.done ? Theme.successGreenBorder : Theme.borderMuted
                    }
                }
            }
        }

        RowLayout {
            id: stepActions
            spacing: Theme.space4 * UiMetrics.uiScale

            TechButton {
                objectName: "refreshWorkflow"
                text: rootWindow.narrowMode ? "刷新" : "刷新状态"
                Layout.preferredWidth: 96 * UiMetrics.uiScale
                Layout.preferredHeight: Theme.heightControl * UiMetrics.uiScale
                onClicked: WorkflowController.refresh()
            }
            TechButton {
                objectName: "backWorkflow"
                text: rootWindow.narrowMode ? "回退" : "回退一步"
                Layout.preferredWidth: 96 * UiMetrics.uiScale
                Layout.preferredHeight: Theme.heightControl * UiMetrics.uiScale
                enabled: WorkflowController.canGoBack
                onClicked: WorkflowController.goBack()
            }
            TechButton {
                objectName: "restartWorkflow"
                text: rootWindow.narrowMode ? "重启" : "重新开始"
                Layout.preferredWidth: 96 * UiMetrics.uiScale
                Layout.preferredHeight: Theme.heightControl * UiMetrics.uiScale
                enabled: !WorkflowController.busy
                onClicked: restartDialog.open()
            }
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
