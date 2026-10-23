import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import "../components"

Item {
    FilePickerDialog {
        id: resultDialog
        dialogTitle: "保存演示结果"
        selectExisting: false
        nameFilters: ["*.json"]
        startFolder: (typeof AppDataDir === "string") ? AppDataDir : ""
        onFileAccepted: WorkflowController.saveResult(fileUrl)
    }
    ColumnLayout {
        anchors.fill: parent
        spacing: 12 * UiMetrics.uiScale

        PageHeader { title: "记录维护"; subtitle: "RECORDS" }

        // 发光 TabBar
        Rectangle {
            Layout.fillWidth: true
            height: Theme.heightControl * UiMetrics.uiScale
            color: "transparent"
            radius: ((Theme.radiusMedium) * UiMetrics.uiScale)

            Rectangle {
                anchors.fill: parent
                radius: parent.radius
                gradient: Gradient {
                    GradientStop { position: 0.0; color: Theme.bgCardTop }
                    GradientStop { position: 1.0; color: Theme.bgCardBottom }
                }
                border.color: Theme.divider
                border.width: 1
            }

            TabBar {
                id: recordTabs
                anchors.fill: parent
                anchors.margins: 4 * UiMetrics.uiScale
                background: Rectangle { color: "transparent" }

                TabButton { text: "作业记录" }
                TabButton { text: "工艺配方" }
                TabButton { text: "报警记录" }
            }
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: recordTabs.currentIndex

            TechCard {
                cardColorTop: Theme.bgCardTop
                cardColorBottom: Theme.bgCardBottom
                Text {
                    anchors.centerIn: parent; text: "作业记录列表"
                    color: Theme.textDisabled; font.pixelSize: ((Theme.fontSizeNormal) * UiMetrics.uiScale)
                }
            }
            TechCard {
                cardColorTop: Theme.bgCardTop
                cardColorBottom: Theme.bgCardBottom
                ColumnLayout {
                    anchors.centerIn: parent
                    Text { text: "工艺配方列表"; color: Theme.textDisabled; font.pixelSize: ((Theme.fontSizeNormal) * UiMetrics.uiScale) }
                    TechButton {
                        text: "刷新配方"
                        onClicked: RecipeManager.refreshList()
                    }
                }
            }
            TechCard {
                cardColorTop: Theme.bgCardTop
                cardColorBottom: Theme.bgCardBottom
                Text {
                    anchors.centerIn: parent; text: "报警记录列表"
                    color: Theme.textDisabled; font.pixelSize: ((Theme.fontSizeNormal) * UiMetrics.uiScale)
                }
            }
        }

        RowLayout {
            spacing: 8 * UiMetrics.uiScale
            TechButton { text: "保存演示结果"; enabled: WorkflowController.currentStep === 6 && !WorkflowController.busy; onClicked: resultDialog.open(); Layout.preferredHeight: Theme.heightControlPrimary * UiMetrics.uiScale }
            TechButton { text: "导出YAML"; Layout.preferredHeight: Theme.heightControlPrimary * UiMetrics.uiScale }
            Item { Layout.fillWidth: true }
        }
    }
}
