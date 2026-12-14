import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import "../components"
import "../dialogs"

Item {
    id: dashboard

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.space12 * UiMetrics.uiScale

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Theme.space12 * UiMetrics.uiScale

            TechCard {
                id: viewportPanel
                objectName: "dashboardViewport"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: dashboard.width * 7 / 12
                Layout.minimumWidth: 0
                clip: true
                topHighlight: false

                Item {
                    anchors.fill: parent

                    Robot3DView {
                        objectName: "dashboard3DView"
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.bottom: viewportToolbar.top
                    }

                    Rectangle {
                        id: viewportToolbar
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: 48 * UiMetrics.uiScale
                        color: Theme.bgCardBottom
                        border.color: Theme.borderMuted
                        border.width: 1

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: Theme.space12 * UiMetrics.uiScale
                            anchors.rightMargin: Theme.space12 * UiMetrics.uiScale
                            spacing: Theme.space8 * UiMetrics.uiScale

                            TechButton {
                                text: "＋ 新建打磨任务"
                                primary: true
                                Layout.preferredWidth: 152 * UiMetrics.uiScale
                                Layout.preferredHeight: Theme.heightControl * UiMetrics.uiScale
                                enabled: !WorkflowController.busy
                                onClicked: newTaskDialog.open()
                            }
                            TechButton {
                                text: "⌁ 设备自检"
                                Layout.preferredWidth: 120 * UiMetrics.uiScale
                                Layout.preferredHeight: Theme.heightControl * UiMetrics.uiScale
                                enabled: WorkflowController.currentStep === 0 && !WorkflowController.busy
                                onClicked: WorkflowController.checkDevices()
                            }
                            Item { Layout.fillWidth: true }
                            Text {
                                visible: !rootWindow.narrowMode
                                text: "STEP 模型 · 视角可交互"
                                color: Theme.textLabel
                                font.pixelSize: Theme.fontSizeUnit * UiMetrics.uiScale
                            }
                        }
                    }
                }
            }

            GridLayout {
                id: hardwareMatrix
                objectName: "dashboardDeviceMatrix"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: dashboard.width * 5 / 12
                Layout.minimumWidth: 0
                columns: 2
                rowSpacing: Theme.space12 * UiMetrics.uiScale
                columnSpacing: Theme.space12 * UiMetrics.uiScale

                DeviceStatusCard {
                    deviceName: "KUKA 机械臂"
                    iconSource: "qrc:/images/icon_robot.png"
                    deviceState: MachineController.connected ? "已连接" : "未连接"
                    stateCode: MachineController.connected ? 1 : 0
                    metrics: [
                        { label: "通信协议", value: MachineController.protocol.toUpperCase() },
                        { label: "会话状态", value: MachineController.connectionState },
                        { label: "机器人状态", value: MachineController.robotState },
                        { label: "反馈时效", value: MachineController.feedbackValid ? MachineController.feedbackAgeMs + " ms" : "无有效反馈" }
                    ]
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumWidth: 0
                }
                DeviceStatusCard {
                    deviceName: "3D 相机"
                    iconSource: "qrc:/images/icon_camera.png"
                    deviceState: CameraController.connected ? "已连接" : "未连接"
                    stateCode: CameraController.connected ? 1 : 0
                    metrics: [
                        { label: "设备品牌", value: CameraController.vendorName(CameraController.vendor) },
                        { label: "采集状态", value: CameraController.cameraState },
                        { label: "点云规模", value: CameraController.pointCloudCount > 0 ? CameraController.pointCloudCount + " pts" : "--" },
                        { label: "设备型号", value: CameraController.deviceName || "未识别" }
                    ]
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumWidth: 0
                }
                DeviceStatusCard {
                    deviceName: "六维力控系统"
                    iconSource: "qrc:/images/icon_force.png"
                    deviceState: ForceController.connected ? ForceController.forceState : "未连接"
                    stateCode: ForceController.connected ? 1 : 0
                    metrics: [
                        { label: "当前力 Fz", value: ForceController.currentForceZ.toFixed(1) + " N" },
                        { label: "目标力", value: ForceController.targetForce.toFixed(1) + " N" },
                        { label: "力值上限", value: ForceController.maxForce.toFixed(1) + " N" },
                        { label: "零点状态", value: ForceController.zeroed ? "已清零" : "未清零" }
                    ]
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumWidth: 0
                }
                DeviceStatusCard {
                    deviceName: "电主轴执行器"
                    iconSource: "qrc:/images/icon_spindle.png"
                    deviceState: "待机"
                    stateCode: 2
                    metrics: [
                        { label: "规划转速", value: PlanningController.spindleSpeed.toFixed(0) + " rpm" },
                        { label: "打磨速度", value: PlanningController.sandingSpeed.toFixed(1) + " mm/s" },
                        { label: "磨头直径", value: PlanningController.toolDiameter.toFixed(1) + " mm" },
                        { label: "轨迹点数", value: PlanningController.trajectoryPoints > 0 ? PlanningController.trajectoryPoints : "--" }
                    ]
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumWidth: 0
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: 200 * UiMetrics.uiScale
            spacing: Theme.space12 * UiMetrics.uiScale

            TechCard {
                objectName: "dashboardTaskPanel"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: dashboard.width * 5 / 12
                Layout.minimumWidth: 0
                cornerMark: true

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: Theme.space12 * UiMetrics.uiScale
                    anchors.leftMargin: Theme.space24 * UiMetrics.uiScale
                    spacing: Theme.space4 * UiMetrics.uiScale

                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            text: "当前任务与工艺配方"
                            color: Theme.textTitle
                            font.bold: true
                            font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                        }
                        Item { Layout.fillWidth: true }
                        Text {
                            text: TaskManager.taskState || "IDLE"
                            color: Theme.primaryCyan
                            font.family: UiMetrics.fontFamilyMono
                            font.pixelSize: Theme.fontSizeUnit * UiMetrics.uiScale
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        text: (TaskManager.taskId || "未创建任务") + "  ·  " + (RecipeManager.currentRecipe || "未选择配方")
                        color: Theme.primaryCyan
                        font.family: UiMetrics.fontFamilyMono
                        font.bold: true
                        font.pixelSize: Theme.fontSizeNormal * UiMetrics.uiScale
                        elide: Text.ElideRight
                    }

                    GridLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        columns: 3
                        rowSpacing: Theme.space4 * UiMetrics.uiScale
                        columnSpacing: Theme.space8 * UiMetrics.uiScale

                        Repeater {
                            model: [
                                { label: "目标打磨力", value: PlanningController.targetForce.toFixed(1) + " N" },
                                { label: "安全力上限", value: PlanningController.maxForce.toFixed(1) + " N" },
                                { label: "路径类型", value: PlanningController.pathType },
                                { label: "轨迹点数", value: PlanningController.trajectoryPoints },
                                { label: "路径长度", value: PlanningController.pathLengthM.toFixed(2) + " m" },
                                { label: "执行进度", value: ExecutionController.progressPercent + " %" }
                            ]

                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 0
                                Text {
                                    Layout.fillWidth: true
                                    text: modelData.label
                                    color: Theme.textLabel
                                    font.pixelSize: Theme.fontSizeUnit * UiMetrics.uiScale
                                    elide: Text.ElideRight
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: modelData.value
                                    color: Theme.textBody
                                    font.family: UiMetrics.fontFamilyMono
                                    font.bold: true
                                    font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                                    elide: Text.ElideRight
                                }
                            }
                        }
                    }

                    ProgressBar {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 8 * UiMetrics.uiScale
                        from: 0
                        to: 100
                        value: ExecutionController.progressPercent

                        background: Rectangle {
                            radius: height / 2
                            color: Theme.bgSlot
                            border.color: Theme.borderMuted
                            border.width: 1
                        }
                        contentItem: Item {
                            Rectangle {
                                width: parent.width * ExecutionController.progressPercent / 100
                                height: parent.height
                                radius: height / 2
                                color: Theme.primaryBlue
                            }
                        }
                    }
                }
            }

            ForceChart {
                objectName: "dashboardForceChart"
                chartTitle: "演示力控曲线 · 非实时传感器数据"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: dashboard.width * 7 / 12
                Layout.minimumWidth: 0
            }
        }
    }

    TaskDialog {
        id: newTaskDialog
        parent: Overlay.overlay
    }
}
