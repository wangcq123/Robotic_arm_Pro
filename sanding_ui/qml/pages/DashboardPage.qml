import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import "../components"

Item {
    ColumnLayout {
        anchors.fill: parent
        spacing: 12 * UiMetrics.uiScale

        // ── Page title ─────────────────
        PageHeader { title: "首页总览"; subtitle: "OVERVIEW" }

        // ── Device status cards（4 列网格）────────
        GridLayout {
            Layout.fillWidth: true
            columns: 4
            rowSpacing: 12 * UiMetrics.uiScale
            columnSpacing: 12 * UiMetrics.uiScale

            DeviceStatusCard {
                deviceName: "机械臂 (KUKA)"
                iconSource: "qrc:/images/icon_robot.png"
                deviceState: MachineController.connected ? "已连接" : "未连接"
                stateCode: MachineController.connected ? 1 : 0
                Layout.fillWidth: true
                Layout.preferredHeight: 96 * UiMetrics.uiScale
            }
            DeviceStatusCard {
                deviceName: "3D相机"
                iconSource: "qrc:/images/icon_camera.png"
                deviceState: CameraController.connected ? "已连接" : "未连接"
                stateCode: CameraController.connected ? 1 : 0
                Layout.fillWidth: true
                Layout.preferredHeight: 96 * UiMetrics.uiScale
            }
            DeviceStatusCard {
                deviceName: "力控系统"
                iconSource: "qrc:/images/icon_force.png"
                deviceState: ForceController.connected ? "已连接" : "未连接"
                stateCode: ForceController.connected ? 1 : 0
                Layout.fillWidth: true
                Layout.preferredHeight: 96 * UiMetrics.uiScale
            }
            DeviceStatusCard {
                deviceName: "打磨主轴"
                iconSource: "qrc:/images/icon_spindle.png"
                deviceState: "待机"
                stateCode: 1
                Layout.fillWidth: true
                Layout.preferredHeight: 96 * UiMetrics.uiScale
            }
            DeviceStatusCard {
                deviceName: "安全门"
                iconSource: "qrc:/images/icon_door.png"
                deviceState: SafetyController.safetyDoorClosed ? "已关闭" : "已打开"
                stateCode: SafetyController.safetyDoorClosed ? 1 : 3
                Layout.fillWidth: true
                Layout.preferredHeight: 96 * UiMetrics.uiScale
            }
            DeviceStatusCard {
                deviceName: "急停回路"
                iconSource: "qrc:/images/icon_estop.png"
                deviceState: SafetyController.estopReleased ? "正常" : "已触发"
                stateCode: SafetyController.estopReleased ? 1 : 3
                Layout.fillWidth: true
                Layout.preferredHeight: 96 * UiMetrics.uiScale
            }
        }

        // ── Quick actions ──────────────
        RowLayout {
            Layout.fillWidth: true
            spacing: 12 * UiMetrics.uiScale

            TechButton {
                text: "＋  新建打磨任务"
                Layout.preferredWidth: 200 * UiMetrics.uiScale
                Layout.preferredHeight: 48 * UiMetrics.uiScale
                enabled: !WorkflowController.busy
                onClicked: TaskManager.newTask("工件-001", "操作员")
            }

            TechButton {
                text: "⌁  设备自检"
                enabled: WorkflowController.currentStep === 0 && !WorkflowController.busy
                onClicked: WorkflowController.checkDevices()
                buttonColor: Theme.primaryCyan
                buttonColor2: Theme.accentDeep
                Layout.preferredWidth: 150 * UiMetrics.uiScale
                Layout.preferredHeight: 48 * UiMetrics.uiScale
            }

            Item { Layout.fillWidth: true }
        }

        // ── Current task info ──────────
        TechCard {
            Layout.fillWidth: true
            Layout.preferredHeight: 88 * UiMetrics.uiScale
            cardColorTop: Theme.bgCardTop
            cardColorBottom: Theme.bgCardBottom
            cornerMark: true

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12 * UiMetrics.uiScale

                Text {
                    text: "当前任务"
                    color: Theme.textSecondary
                    font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                }
                Text {
                    text: TaskManager.taskId || "无"
                    color: Theme.textPrimary
                    font.pixelSize: ((Theme.fontSizeNormal) * UiMetrics.uiScale)
                    font.bold: true
                }
                Text {
                    text: "状态：" + (TaskManager.taskState || "空闲")
                    color: Theme.textSecondary
                    font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                }
            }
        }
    }
}
