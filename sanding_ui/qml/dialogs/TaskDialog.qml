import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import "../components"

Dialog {
    id: taskDialog
    modal: true
    title: "新建任务"

    x: (parent.width - width) / 2
    y: (parent.height - height) / 2
    width: 380 * UiMetrics.uiScale

    background: Rectangle {
        color: "transparent"
        radius: ((Theme.radiusMedium) * UiMetrics.uiScale) + 2

        // 霓虹光晕边框
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: "transparent"
            border.color: Theme.accent
            border.width: 3 * UiMetrics.uiScale
            opacity: 0.28
        }
        // 渐变主体
        Rectangle {
            anchors.fill: parent
            anchors.margins: 4
            radius: ((Theme.radiusMedium) * UiMetrics.uiScale)
            gradient: Gradient {
                GradientStop { position: 0.0; color: Theme.bgCardTop }
                GradientStop { position: 1.0; color: Theme.bgCardBottom }
            }
            border.color: Theme.divider
            border.width: 1
        }
    }

    header: Text {
        text: taskDialog.title
        color: Theme.textPrimary
        font.pixelSize: ((Theme.fontSizeCardTitle) * UiMetrics.uiScale)
        font.bold: true
        padding: 16 * UiMetrics.uiScale
        style: Text.Sunken
        styleColor: Theme.primaryCyanBorder
    }

    contentItem: ColumnLayout {
        spacing: 12 * UiMetrics.uiScale

        TextField {
            id: workpieceField
            Layout.fillWidth: true
            placeholderText: "工件型号"
            color: Theme.textPrimary
            background: Rectangle {
                id: wfBg
                color: Theme.bgPanel2; radius: 4; border.color: workpieceField.activeFocus ? Theme.accent : Theme.divider
                Rectangle {
                    visible: workpieceField.activeFocus
                    anchors.fill: parent; anchors.margins: -2
                    radius: 6; color: "transparent"
                    border.color: Theme.accent; border.width: 2; opacity: 0.35
                }
            }
        }
        TextField {
            id: operatorField
            Layout.fillWidth: true
            placeholderText: "操作人员"
            color: Theme.textPrimary
            background: Rectangle {
                id: opBg
                color: Theme.bgPanel2; radius: 4; border.color: operatorField.activeFocus ? Theme.accent : Theme.divider
                Rectangle {
                    visible: operatorField.activeFocus
                    anchors.fill: parent; anchors.margins: -2
                    radius: 6; color: "transparent"
                    border.color: Theme.accent; border.width: 2; opacity: 0.35
                }
            }
        }

        RowLayout {
            TechButton {
                text: "创建"
                onClicked: {
                    TaskManager.newTask(workpieceField.text, operatorField.text)
                    taskDialog.close()
                }
            }
            TechButton { text: "取消"; buttonColor: Theme.primaryCyan; buttonColor2: Theme.accentDeep; onClicked: taskDialog.close() }
        }
    }
}
