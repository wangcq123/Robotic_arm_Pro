import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import "../components"

Item {
    ColumnLayout {
        anchors.fill: parent
        spacing: 12 * UiMetrics.uiScale

        PageHeader { title: "打磨执行"; subtitle: "EXECUTION" }

        TechCard {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: 200 * UiMetrics.uiScale
            cardColorTop: Theme.bgCardTop
            cardColorBottom: Theme.bgCardBottom

            Text {
                anchors.centerIn: parent
                text: "实时机器人姿态"
                color: Theme.textDisabled
                font.pixelSize: ((Theme.fontSizeNormal) * UiMetrics.uiScale)
            }
        }

        Flow {
            Layout.fillWidth: true
            spacing: 8 * UiMetrics.uiScale

            MetricCard { label: "进度"; value: ExecutionController.progressPercent + "%"; unit: "" }
            MetricCard { label: "已运行"; value: ExecutionController.elapsedTimeSec.toFixed(0); unit: "s" }
            MetricCard {
                label: "当前力"
                value: ForceController.currentForceZ.toFixed(1)
                unit: "N"
            }
            MetricCard { label: "主轴转速"; value: PlanningController.spindleSpeed.toFixed(0); unit: "rpm" }
        }

        ForceChart {
            Layout.fillWidth: true
            Layout.preferredHeight: 120 * UiMetrics.uiScale
        }

        TechCard {
            Layout.fillWidth: true
            Layout.preferredHeight: 180 * UiMetrics.uiScale
            cardColorTop: Theme.bgCardTop
            cardColorBottom: Theme.bgCardBottom
            SupervisedExecutionPanel {
                anchors.fill: parent
                anchors.margins: 8 * UiMetrics.uiScale
            }
        }

        Flow {
            Layout.fillWidth: true
            spacing: 8 * UiMetrics.uiScale
            TechButton {
                text: "开始演示"
                enabled: WorkflowController.currentStep === 5 && !WorkflowController.busy
                Layout.preferredHeight: Theme.heightControlPrimary * UiMetrics.uiScale
                onClicked: startDialog.open()
            }
            TechButton {
                text: ExecutionController.executionState === "PAUSED" ? "继续" : "暂停"
                enabled: ExecutionController.executionState === "RUNNING" || ExecutionController.executionState === "PAUSED"
                buttonColor: Theme.primaryCyan
                buttonColor2: Theme.accentDeep
                Layout.preferredHeight: Theme.heightControlPrimary * UiMetrics.uiScale
                onClicked: ExecutionController.executionState === "PAUSED"
                           ? ExecutionController.resumeExecution() : ExecutionController.pauseExecution()
            }
            TechButton {
                text: "退刀演示"
                enabled: ExecutionController.executionState === "RUNNING" || ExecutionController.executionState === "PAUSED"
                buttonColor: Theme.statusWarning
                buttonColor2: Theme.warningAmber
                Layout.preferredHeight: Theme.heightControlPrimary * UiMetrics.uiScale
                onClicked: ExecutionController.safeRetract()
            }
            TechButton {
                text: "停止"
                enabled: ExecutionController.executionState === "RUNNING" || ExecutionController.executionState === "PAUSED"
                buttonColor: Theme.statusFault
                buttonColor2: Theme.dangerRed
                Layout.preferredHeight: Theme.heightControlPrimary * UiMetrics.uiScale
                onClicked: ExecutionController.stopExecution()
            }
            TechButton {
                text: "结束演示"
                enabled: ExecutionController.executionState === "RUNNING" || ExecutionController.executionState === "PAUSED"
                onClicked: WorkflowController.finishDemo()
            }
        }

        // 真实轨迹（RSI）——默认关闭；无真实输入/许可时禁止真实运动。
        Flow {
            Layout.fillWidth: true
            spacing: 8 * UiMetrics.uiScale
            visible: RsiTrajectoryController.available

            TechButton {
                text: RsiTrajectoryController.mode === "demo" ? "进入监视" : "退出监视"
                enabled: RsiTrajectoryController.mode !== "rsi_trajectory"
                Layout.preferredHeight: Theme.heightControlPrimary * UiMetrics.uiScale
                onClicked: RsiTrajectoryController.setMode(RsiTrajectoryController.mode === "demo" ? "monitor" : "demo")
            }
            TechButton {
                text: "真实轨迹模式"
                enabled: RsiTrajectoryController.profileEnabled && RsiTrajectoryController.mode !== "rsi_trajectory"
                Layout.preferredHeight: Theme.heightControlPrimary * UiMetrics.uiScale
                onClicked: RsiTrajectoryController.setMode("rsi_trajectory")
            }
            TechButton {
                text: "加载轨迹"
                enabled: RsiTrajectoryController.mode === "rsi_trajectory"
                Layout.preferredHeight: Theme.heightControlPrimary * UiMetrics.uiScale
                onClicked: rsiTrajectoryDialog.open()
            }
            TechButton {
                text: "准备"
                enabled: RsiTrajectoryController.trajectoryLoaded
                Layout.preferredHeight: Theme.heightControlPrimary * UiMetrics.uiScale
                onClicked: RsiTrajectoryController.prepareTrajectory()
            }
            TechButton {
                text: "启动真实轨迹"
                enabled: RsiTrajectoryController.prepared
                buttonColor: Theme.statusFault
                buttonColor2: Theme.dangerRed
                Layout.preferredHeight: Theme.heightControlPrimary * UiMetrics.uiScale
                onClicked: rsiStartDialog.open()
            }
            TechButton {
                text: "暂停"
                enabled: RsiTrajectoryController.running
                buttonColor: Theme.primaryCyan
                buttonColor2: Theme.accentDeep
                Layout.preferredHeight: Theme.heightControlPrimary * UiMetrics.uiScale
                onClicked: RsiTrajectoryController.pauseTrajectory()
            }
            TechButton {
                text: "停止"
                enabled: RsiTrajectoryController.running
                buttonColor: Theme.statusFault
                buttonColor2: Theme.dangerRed
                Layout.preferredHeight: Theme.heightControlPrimary * UiMetrics.uiScale
                onClicked: RsiTrajectoryController.stopTrajectory()
            }
            TechButton {
                text: "复位故障"
                visible: RsiTrajectoryController.runtimeState === "FAULT"
                Layout.preferredHeight: Theme.heightControlPrimary * UiMetrics.uiScale
                onClicked: RsiTrajectoryController.resetFault()
            }
        }

        Text {
            Layout.fillWidth: true
            visible: RsiTrajectoryController.available
            text: "RSI " + RsiTrajectoryController.mode
                  + " · 会话 " + RsiTrajectoryController.sessionState
                  + " · 运行 " + RsiTrajectoryController.runtimeState
                  + (RsiTrajectoryController.permitActive ? " · 许可有效" : " · 无真实许可")
                  + (RsiTrajectoryController.errorMessage.length > 0 ? " · " + RsiTrajectoryController.errorMessage : "")
            color: RsiTrajectoryController.errorMessage.length > 0 ? Theme.statusFault : Theme.textDisabled
            font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
            elide: Text.ElideRight
        }
    }
    FilePickerDialog {
        id: rsiTrajectoryDialog
        dialogTitle: "选择关节轨迹文件"
        nameFilters: ["*.json", "*"]
        selectExisting: true
        startFolder: (typeof AppDataDir === "string") ? AppDataDir : ""
        onFileAccepted: RsiTrajectoryController.loadTrajectory(fileUrl)
    }
    ConfirmDialog {
        id: rsiStartDialog
        parent: Overlay.overlay
        dialogTitle: "启动真实轨迹"
        message: "该操作将在满足全部真实联锁与许可后驱动机械臂；当前上位机默认禁止真实运动。是否继续？"
        onAccepted: RsiTrajectoryController.startTrajectory()
    }
    ConfirmDialog {
        id: startDialog
        parent: Overlay.overlay
        dialogTitle: "开始执行演示"
        message: "仅运行界面状态演示，不下发机械臂运动指令。是否继续？"
        onAccepted: WorkflowController.startDemo()
    }
}
