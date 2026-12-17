import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import "../components"
import "../dialogs"

// 设备标定页：相机标定 / 机械臂标定 / 机械臂控制 / 参数面板 四个独立标签。
// 切换标签只切换展示，不连接设备、不采样、不发起运动。QML 不直接操作硬件。
Item {
    id: calibrationPage
    property bool sceneActivated: false
    property int lastTabIndex: 0

    // RSI 视为已同步：以真实连接状态为准，绑定成功不等于就绪。
    readonly property bool rsiSynchronized: MachineController.connectionState === "CONNECTED"
    readonly property bool motionPermitted: SafetyController.realMotionAllowed
    readonly property bool rsiStepChannel: RsiTrajectoryController.mode === "rsi_trajectory"
                                           && MachineController.feedbackValid
                                           && MachineController.feedbackSource.indexOf("rsi") === 0
    readonly property bool ekiStepChannel: MachineController.ekiConnected
    readonly property bool stepAvailable: motionPermitted
        && ((rsiStepChannel && !RsiTrajectoryController.stepPending && !RsiTrajectoryController.running)
            || (ekiStepChannel && MachineController.ekiSupports("step") && !MachineController.ekiMotionBusy))
    readonly property string motionReason: {
        if (!rsiStepChannel && !ekiStepChannel)
            return "尚未与机器人建立有效会话/实际位姿反馈"
        if (!SafetyController.hasFreshRealInputs)
            return "缺少新鲜真实安全输入"
        if (!SafetyController.realMotionAllowed)
            return "未授予真实运动许可"
        if (rsiStepChannel && RsiTrajectoryController.stepPending)
            return "单轴步进进行中，单次只接受一个操作，不排队"
        if (ekiStepChannel && !MachineController.ekiSupports("step"))
            return "当前 EKI 机器人端未声明步进能力，按钮禁用"
        if (ekiStepChannel && MachineController.ekiMotionBusy)
            return "EKI 运动请求等待确认，不排队"
        return ""
    }
    function requestManualStep(axis, direction) {
        if (calibrationPage.rsiStepChannel)
            RsiTrajectoryController.stepJoint(axis, direction)
        else if (calibrationPage.ekiStepChannel)
            MachineController.requestEkiStep(axis, direction)
    }

    Component.onCompleted: {
        if (visible)
            sceneActivated = true
    }
    onVisibleChanged: {
        if (visible)
            sceneActivated = true
    }

    function openCalibration(kind) {
        calibrationDialog.openFor(kind)
    }
    function mm(v) { return Number(v).toFixed(2) }

    ColumnLayout {
        anchors.fill: parent
        spacing: 12 * UiMetrics.uiScale

        PageHeader { title: "设备标定"; subtitle: "CALIBRATION" }

        TabBar {
            id: calibrationTabs
            objectName: "calibrationTabs"
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.heightControlPrimary * UiMetrics.uiScale
            background: Rectangle {
                color: Theme.bgSlot
                radius: Theme.radiusSmall * UiMetrics.uiScale
                border.color: Theme.borderMuted
            }
            Repeater {
                model: ["相机标定", "机械臂标定", "机械臂控制", "参数面板"]
                TabButton {
                    id: calibrationTab
                    text: modelData
                    background: Rectangle {
                        color: calibrationTab.checked ? Theme.primaryCyanSoft : "transparent"
                        radius: Theme.radiusSmall * UiMetrics.uiScale
                        border.color: calibrationTab.checked ? Theme.primaryCyanBorder : "transparent"
                    }
                    contentItem: Text {
                        text: calibrationTab.text
                        color: calibrationTab.checked ? Theme.primaryCyan : Theme.textLabel
                        font.pixelSize: Theme.fontSizeNormal * UiMetrics.uiScale
                        font.bold: calibrationTab.checked
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: calibrationTabs.currentIndex

            // ── 0 相机标定（相机采集准备 + 手眼标定）────────────
            ScrollView {
                id: cameraScroll
                clip: true
                contentWidth: availableWidth
                ColumnLayout {
                    width: cameraScroll.availableWidth
                    spacing: 12 * UiMetrics.uiScale

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8 * UiMetrics.uiScale
                        MetricCard {
                            label: "手眼样本"
                            value: CalibrationController.handEyeSampleCount
                            unit: "组"
                        }
                        MetricCard {
                            label: "手眼误差"
                            value: CalibrationController.handEyeApplied
                                   ? calibrationPage.mm(CalibrationController.handEyeErrorMm) : "--"
                            unit: "mm"
                        }
                        MetricCard {
                            label: "相机"
                            numeric: false
                            value: CameraController.vendorName(CameraController.vendor)
                                   + (CameraController.connected ? " 已连接" : " 未连接")
                            unit: ""
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        text: "手眼安装方式："
                              + (CalibrationController.mounting === "eye_in_hand"
                                 ? "眼在手上（相机随法兰）" : "眼在手外（相机固定）")
                        color: Theme.textSecondary
                        wrapMode: Text.Wrap
                        font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                    }

                    Text {
                        Layout.fillWidth: true
                        visible: CalibrationController.handEyeInvalidReason.length > 0
                        text: "手眼结果已失效：" + CalibrationController.handEyeInvalidReason
                        color: Theme.statusWarning
                        wrapMode: Text.Wrap
                        font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8 * UiMetrics.uiScale
                        Text {
                            text: "相机品牌"
                            color: Theme.textSecondary
                            font.pixelSize: ((Theme.fontSizeNormal) * UiMetrics.uiScale)
                        }
                        Repeater {
                            model: CameraController.availableVendors()
                            delegate: TechButton {
                                text: CameraController.vendorName(modelData)
                                implicitWidth: 90 * UiMetrics.uiScale
                                implicitHeight: 32 * UiMetrics.uiScale
                                buttonColor: CameraController.vendor === modelData ? Theme.accent : Theme.primaryCyan
                                buttonColor2: CameraController.vendor === modelData ? Theme.accentDeep : Theme.accentDeep
                                onClicked: {
                                    if (CameraController.vendor !== modelData) {
                                        vendorConfirm.pendingVendor = modelData
                                        vendorConfirm.open()
                                    }
                                }
                            }
                        }
                        Item { Layout.fillWidth: true }
                    }

                    TechCard {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 240 * UiMetrics.uiScale
                        cardColorTop: Theme.bgCardTop
                        cardColorBottom: Theme.bgCardBottom
                        clip: true

                        Loader {
                            anchors.fill: parent
                            anchors.margins: 4
                            // 首次进入后保持 Scene3D 实例，避免切换标签或页面时
                            // 销毁 OpenGL 资源却无法重新取得上下文。
                            active: calibrationPage.sceneActivated
                            asynchronous: false
                            sourceComponent: Component { Robot3DView { } }
                        }
                    }

                    RowLayout {
                        spacing: 8 * UiMetrics.uiScale
                        TechButton {
                            text: "手眼标定"
                            Layout.preferredWidth: 120 * UiMetrics.uiScale
                            Layout.preferredHeight: Theme.heightControlPrimary * UiMetrics.uiScale
                            onClicked: calibrationPage.openCalibration("handeye")
                        }
                        Item { Layout.fillWidth: true }
                    }

                    Text {
                        Layout.fillWidth: true
                        text: CalibrationController.handEyeResultReady
                              ? "手眼结果：" + CalibrationController.handEyeResultSummary
                              : "手眼标定：尚无结果，请打开对话框采集并计算。"
                        color: Theme.textSecondary
                        wrapMode: Text.Wrap
                        font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                    }
                }
            }

            // ── 1 机械臂标定（TCP + 工具负载）─────────────────
            ScrollView {
                id: robotScroll
                clip: true
                contentWidth: availableWidth
                ColumnLayout {
                    width: robotScroll.availableWidth
                    spacing: 12 * UiMetrics.uiScale

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8 * UiMetrics.uiScale
                        MetricCard {
                            label: "TCP 样本"
                            value: CalibrationController.tcpSampleCount
                            unit: "组"
                        }
                        MetricCard {
                            label: "TCP 误差"
                            value: CalibrationController.tcpApplied
                                   ? calibrationPage.mm(CalibrationController.tcpErrorMm) : "--"
                            unit: "mm"
                        }
                        MetricCard {
                            label: "机器人"
                            numeric: false
                            value: MachineController.connected ? "已连接" : "未连接"
                            unit: ""
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        visible: CalibrationController.tcpInvalidReason.length > 0
                        text: "TCP 结果已失效：" + CalibrationController.tcpInvalidReason
                        color: Theme.statusWarning
                        wrapMode: Text.Wrap
                        font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: robotPose.implicitHeight + 16 * UiMetrics.uiScale
                        color: Theme.bgSlot
                        border.color: Theme.divider
                        radius: ((Theme.radiusSmall) * UiMetrics.uiScale)
                        Text {
                            id: robotPose
                            anchors.fill: parent
                            anchors.margins: 8 * UiMetrics.uiScale
                            wrapMode: Text.Wrap
                            text: MachineController.flangePose.valid
                                  ? "法兰位姿  X " + calibrationPage.mm(MachineController.flangePose.x)
                                    + "  Y " + calibrationPage.mm(MachineController.flangePose.y)
                                    + "  Z " + calibrationPage.mm(MachineController.flangePose.z)
                                    + "  A " + calibrationPage.mm(MachineController.flangePose.a)
                                    + "  B " + calibrationPage.mm(MachineController.flangePose.b)
                                    + "  C " + calibrationPage.mm(MachineController.flangePose.c)
                                  : "法兰位姿：无有效反馈"
                            color: MachineController.flangePose.valid ? Theme.textPrimary : Theme.textDisabled
                            font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        text: "工具负载  质量 " + CalibrationController.toolMass.toFixed(1) + " kg   质心 X "
                              + CalibrationController.toolCogX.toFixed(1) + " / Y "
                              + CalibrationController.toolCogY.toFixed(1) + " / Z "
                              + CalibrationController.toolCogZ.toFixed(1) + " mm"
                        color: Theme.textSecondary
                        wrapMode: Text.Wrap
                        font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                    }

                    Text {
                        Layout.fillWidth: true
                        text: "TCP 与工具负载标定；此处不进行机器人本体几何标定。"
                        color: Theme.textDisabled
                        wrapMode: Text.Wrap
                        font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                    }

                    RowLayout {
                        spacing: 8 * UiMetrics.uiScale
                        TechButton {
                            text: "TCP标定"
                            Layout.preferredWidth: 120 * UiMetrics.uiScale
                            Layout.preferredHeight: Theme.heightControlPrimary * UiMetrics.uiScale
                            onClicked: calibrationPage.openCalibration("tcp")
                        }
                        Item { Layout.fillWidth: true }
                    }

                    Text {
                        Layout.fillWidth: true
                        text: CalibrationController.tcpResultReady
                              ? "TCP 结果：" + CalibrationController.tcpResultSummary
                              : "TCP 标定：尚无结果，请打开对话框采集并计算。"
                        color: Theme.textSecondary
                        wrapMode: Text.Wrap
                        font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                    }

                    Text {
                        Layout.fillWidth: true
                        visible: CalibrationController.tcpResultReady
                                 && CalibrationController.tcpOrientationNote.length > 0
                        text: CalibrationController.tcpOrientationNote
                        color: Theme.textDisabled
                        wrapMode: Text.Wrap
                        font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                    }
                }
            }

            // ── 2 机械臂控制（RSI / EKI 连接卡 + 有界步进）────
            ScrollView {
                id: controlScroll
                clip: true
                contentWidth: availableWidth
                ColumnLayout {
                    width: controlScroll.availableWidth
                    spacing: 12 * UiMetrics.uiScale

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8 * UiMetrics.uiScale

                        RobotConnectionCard {
                            Layout.fillWidth: true
                            protocol: "RSI"
                            connected: calibrationPage.rsiSynchronized
                            stateText: RsiTrajectoryController.sessionState + " / "
                                       + RsiTrajectoryController.runtimeState
                            feedbackText: MachineController.feedbackValid
                                          ? "反馈源 " + MachineController.feedbackSource
                                            + "，年龄 " + MachineController.feedbackAgeMs + " ms"
                                          : "反馈：无有效六轴反馈"
                            capabilityText: "档案 " + RsiTrajectoryController.profileName
                                            + (RsiTrajectoryController.profileEnabled ? "（已启用）" : "（未启用）")
                            actionText: "连接"
                            actionEnabled: false
                            reason: "连接仅开放监视；真实运动需现场档案与安全许可"
                        }

                        RobotConnectionCard {
                            Layout.fillWidth: true
                            protocol: "EKI"
                            connected: MachineController.ekiConnected
                            stateText: MachineController.ekiState
                            feedbackText: MachineController.feedbackValid
                                          && MachineController.feedbackSource === "eki"
                                          ? "反馈源 eki，年龄 " + MachineController.feedbackAgeMs + " ms"
                                          : "反馈：无有效六轴反馈"
                            capabilityText: "能力：步进 " + (MachineController.ekiSupports("step") ? "支持" : "未声明")
                                            + " · 使能 " + (MachineController.ekiSupports("enable") ? "支持" : "未声明")
                                            + " · 禁用 " + (MachineController.ekiSupports("disable") ? "支持" : "未声明")
                                            + " · 复位 " + (MachineController.ekiSupports("reset") ? "支持" : "未声明")
                            actionText: MachineController.ekiConnected ? "断开" : "连接"
                            actionEnabled: MachineController.protocol === "eki"
                                           && !RsiTrajectoryController.running
                                           && !RsiTrajectoryController.stepPending
                            reason: MachineController.ekiConnected
                                    ? ""
                                    : "需要协议为 eki 且档案/机器人端已启用；连接成功仅代表有效会话"
                            onActionTriggered: MachineController.ekiConnected
                                               ? MachineController.disconnectRobot()
                                               : MachineController.connectToRobot()
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: controlState.implicitHeight + 16 * UiMetrics.uiScale
                        color: Theme.bgSlot
                        border.color: Theme.divider
                        radius: ((Theme.radiusSmall) * UiMetrics.uiScale)
                        Text {
                            id: controlState
                            anchors.fill: parent
                            anchors.margins: 8 * UiMetrics.uiScale
                            wrapMode: Text.Wrap
                            text: "模式 " + RsiTrajectoryController.mode
                                  + "    机器人状态 " + MachineController.robotState
                                  + "    RSI许可 " + (RsiTrajectoryController.permitActive ? "有效" : "无")
                                  + "\n安全实时输入 " + (SafetyController.hasFreshRealInputs ? "新鲜" : "缺失")
                                  + "    真实运动许可 " + (SafetyController.realMotionAllowed ? "已授予" : "未授予")
                                  + "    工具版本 " + (MachineController.toolVersion !== "" ? MachineController.toolVersion : "—")
                                  + "\nEKI 工具事务 " + MachineController.toolTransactionState + (MachineController.toolStateUnknown ? "（工具状态未知，禁止运动准备）" : "")
                            color: Theme.textSecondary
                            font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        text: "关节有界步进（A1–A6，单次点击一次操作，不连发、不排队）"
                        color: Theme.textSecondary
                        font.pixelSize: ((Theme.fontSizeNormal) * UiMetrics.uiScale)
                    }

                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 12 * UiMetrics.uiScale
                        rowSpacing: 8 * UiMetrics.uiScale

                        Repeater {
                            model: 6
                            delegate: RowLayout {
                                Layout.fillWidth: true
                                spacing: 8 * UiMetrics.uiScale
                                Text {
                                    Layout.preferredWidth: 34 * UiMetrics.uiScale
                                    text: "A" + (index + 1)
                                    color: Theme.textSecondary
                                    font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                                }
                                TechButton {
                                    objectName: "axisStepMinus" + index
                                    text: "−"
                                    enabled: calibrationPage.stepAvailable
                                    implicitWidth: 64 * UiMetrics.uiScale
                                    implicitHeight: 30 * UiMetrics.uiScale
                                    onClicked: calibrationPage.requestManualStep(index, -1)
                                }
                                TechButton {
                                    objectName: "axisStepPlus" + index
                                    text: "+"
                                    enabled: calibrationPage.stepAvailable
                                    implicitWidth: 64 * UiMetrics.uiScale
                                    implicitHeight: 30 * UiMetrics.uiScale
                                    onClicked: calibrationPage.requestManualStep(index, 1)
                                }
                            }
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        text: "运动禁止：" + calibrationPage.motionReason
                        color: Theme.statusWarning
                        wrapMode: Text.Wrap
                        font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                    }
                    Text {
                        objectName: "rsiControlError"
                        Layout.fillWidth: true
                        visible: RsiTrajectoryController.errorMessage.length > 0
                        text: RsiTrajectoryController.errorMessage
                        color: Theme.statusWarning
                        wrapMode: Text.Wrap
                        font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8 * UiMetrics.uiScale
                        TechButton {
                            objectName: "motionStopButton"
                            text: "停止"
                            Layout.fillWidth: true
                            enabled: RsiTrajectoryController.running || MachineController.ekiMotionBusy
                            onClicked: {
                                if (RsiTrajectoryController.running)
                                    RsiTrajectoryController.stopTrajectory()
                                else if (MachineController.ekiMotionBusy)
                                    MachineController.requestEkiStop()
                            }
                        }
                        TechButton {
                            text: "复位故障"
                            Layout.fillWidth: true
                            enabled: RsiTrajectoryController.errorMessage.length > 0
                            onClicked: RsiTrajectoryController.resetFault()
                        }
                        TechButton {
                            objectName: "robotEnableRequest"
                            text: "请求使能"
                            Layout.fillWidth: true
                            enabled: MachineController.ekiConnected && MachineController.ekiSupports("enable")
                                     && !MachineController.ekiMotionBusy
                            onClicked: MachineController.enableRobot()
                        }
                        TechButton {
                            objectName: "robotDisableRequest"
                            text: "请求禁用"
                            Layout.fillWidth: true
                            enabled: MachineController.ekiConnected && MachineController.ekiSupports("disable")
                                     && !MachineController.ekiMotionBusy
                            onClicked: MachineController.disableRobot()
                        }
                        TechButton {
                            objectName: "robotAlarmReset"
                            text: "EKI 复位报警"
                            Layout.fillWidth: true
                            enabled: MachineController.ekiConnected && MachineController.ekiSupports("reset")
                                     && !MachineController.ekiMotionBusy
                            onClicked: MachineController.resetAlarm()
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        text: "使能与禁用按机器人能力矩阵提供：未声明时按钮禁用并说明原因；"
                              + "请求结果以机器人反馈为准，不自动启动运动。停止为软件请求，物理急停由安全回路承担。"
                        color: Theme.textDisabled
                        wrapMode: Text.Wrap
                        font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                    }
                }
            }

            // ── 3 参数面板（只读）──────────────────────────
            ScrollView {
                id: parameterScroll
                clip: true
                contentWidth: availableWidth
                ColumnLayout {
                    width: parameterScroll.availableWidth
                    spacing: 12 * UiMetrics.uiScale
                    Text {
                        Layout.fillWidth: true
                        text: "系统参数 · 当前控制器值（只读）"
                        color: Theme.textPrimary
                        font.pixelSize: Theme.fontSizeCardTitle * UiMetrics.uiScale
                        wrapMode: Text.Wrap
                    }
                    Repeater {
                        model: [
                            ["速度倍率", (ExecutionController.speedScale * 100).toFixed(0) + " %"],
                            ["力控阈值", PlanningController.maxForce.toFixed(1) + " N"],
                            ["主轴转速", PlanningController.spindleSpeed.toFixed(0) + " RPM"],
                            ["进给速率", PlanningController.sandingSpeed.toFixed(1) + " mm/s"],
                            ["打磨压力", PlanningController.targetForce.toFixed(1) + " N"]
                        ]
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 48 * UiMetrics.uiScale
                            color: Theme.bgPanel1
                            border.color: Theme.divider
                            radius: (Theme.radiusSmall * UiMetrics.uiScale)
                            RowLayout {
                                anchors.fill: parent
                                anchors.margins: (12 * UiMetrics.uiScale)
                                Text {
                                    Layout.fillWidth: true
                                    text: modelData[0]
                                    color: Theme.textSecondary
                                    font.pixelSize: Theme.fontSizeNormal * UiMetrics.uiScale
                                }
                                Text {
                                    text: modelData[1]
                                    color: Theme.textPrimary
                                    font.family: UiMetrics.fontFamilyMono
                                    font.pixelSize: Theme.fontSizeNormal * UiMetrics.uiScale
                                    Layout.preferredWidth: 120 * UiMetrics.uiScale
                                    horizontalAlignment: Text.AlignRight
                                }
                            }
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        text: "参数来自现有控制器；当前未连接真实工艺执行。"
                        color: Theme.textSecondary
                        wrapMode: Text.Wrap
                        font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                    }
                }
            }
        }
    }

    CalibrationDialog {
        id: calibrationDialog
    }

    ConfirmDialog {
        id: vendorConfirm
        property string pendingVendor: ""
        dialogTitle: "切换相机品牌"
        message: "将断开当前相机并切换为 "
                 + CameraController.vendorName(pendingVendor) + "，是否继续？"
        onAccepted: CameraController.vendor = pendingVendor
    }
    // 离开机械臂控制标签：撤销授权并请求停止；未确认停止前阻止离开并显示状态。
    Connections {
        target: calibrationTabs
        function onCurrentIndexChanged() {
            if (calibrationPage.lastTabIndex === 2 && calibrationTabs.currentIndex !== 2) {
                RsiTrajectoryController.notifyControlContextLost("离开机械臂控制标签")
                if (RsiTrajectoryController.running) {
                    calibrationTabs.currentIndex = 2
                    return
                }
            }
            calibrationPage.lastTabIndex = calibrationTabs.currentIndex
        }
    }

}
