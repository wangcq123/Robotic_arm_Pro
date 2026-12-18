import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import "../components"

Item {
    id: page
    readonly property bool demo: PlanningController.pathPlanMode === "demo"
    readonly property bool planned: PlanningController.pathPlanMode === "planned"
    readonly property bool running: PlanningController.offlinePreviewBusy
    property string parameterUrl: ""
    property bool requested: false
    readonly property var report: requested && planned && !running
                                  ? (PlanningController.offlinePreviewResult || {}) : ({})
    onPlannedChanged: if (!planned) requested = false

    FilePickerDialog {
        parent: Overlay.overlay
        id: picker
        dialogTitle: "选择离线联合预检参数文件"
        nameFilters: ["*"]
        onFileAccepted: {
            page.requested = false
            page.parameterUrl = fileUrl
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 12 * UiMetrics.uiScale

        PageHeader { title: "轨迹仿真"; subtitle: "SIMULATION" }

        TabBar {
            id: simTabs
            objectName: "simulationTabs"
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.heightControlPrimary * UiMetrics.uiScale
            background: Rectangle {
                color: Theme.bgSlot
                radius: Theme.radiusSmall * UiMetrics.uiScale
                border.color: Theme.borderMuted
            }
            Repeater {
                model: ["离线预检", "参数快照", "六轴模型", "碰撞场景", "定时仿真"]
                TabButton {
                    id: simTab
                    text: modelData
                    background: Rectangle {
                        color: simTab.checked ? Theme.primaryCyanSoft : "transparent"
                        radius: Theme.radiusSmall * UiMetrics.uiScale
                        border.color: simTab.checked ? Theme.primaryCyanBorder : "transparent"
                    }
                    contentItem: Text {
                        text: simTab.text
                        color: simTab.checked ? Theme.primaryCyan : Theme.textLabel
                        font.pixelSize: Theme.fontSizeNormal * UiMetrics.uiScale
                        font.bold: simTab.checked
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: simTabs.currentIndex

            Item {
                ColumnLayout {
                    anchors.fill: parent
                    spacing: 8 * UiMetrics.uiScale

                    TechCard {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        cardColorTop: Theme.bgCardTop
                        cardColorBottom: Theme.bgCardBottom

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 12 * UiMetrics.uiScale
                            spacing: 8 * UiMetrics.uiScale

                            Text {
                                text: "离线联合预检"
                                color: Theme.primaryCyan
                                font.pixelSize: Theme.fontSizeNormal * UiMetrics.uiScale
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8 * UiMetrics.uiScale
                                TechButton {
                                    text: "选择参数文件"
                                    enabled: !page.running
                                    onClicked: picker.open()
                                }
                                Text {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: page.parameterUrl ? page.parameterUrl.split("/").pop() : "未选择文件"
                                    textFormat: Text.PlainText
                                    elide: Text.ElideMiddle
                                    color: Theme.textPrimary
                                    font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                                }
                                TechButton {
                                    text: "启动预检"
                                    enabled: page.planned && page.parameterUrl !== "" && !page.running && !WorkflowController.busy
                                    onClicked: {
                                        page.requested = true
                                        PlanningController.runOfflinePreview(page.parameterUrl)
                                    }
                                }
                                TechButton {
                                    text: "取消预检"
                                    enabled: page.running
                                    onClicked: PlanningController.cancelOfflinePreview()
                                }
                                TechButton {
                                    text: "确认离线预检"
                                    enabled: page.planned && page.report.ok === true && !page.running
                                             && WorkflowController.currentStep === 4 && !WorkflowController.busy
                                    onClicked: WorkflowController.confirmPreview()
                                }
                            }
                            Flickable {
                                id: reportView
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                contentWidth: width
                                contentHeight: details.height
                                ScrollBar.vertical: ScrollBar {}
                                Text {
                                    id: details
                                    width: Math.max(0, reportView.width - 16 * UiMetrics.uiScale)
                                    wrapMode: Text.Wrap
                                    textFormat: Text.PlainText
                                    font.pixelSize: Theme.fontSizeNormal * UiMetrics.uiScale
                                    color: page.report.ok === false ? Theme.statusWarning : Theme.textPrimary
                                    text: {
                                        if (!page.planned && !page.running)
                                            return "请先在区域规划页确认打磨目标并生成工艺路径。演示及恢复的预览不能用于联合预检。"
                                        if (!page.requested && !page.running)
                                            return "参数文件需包含工具姿态、起始关节、设备模型、碰撞场景及定时约束。"
                                        var status = PlanningController.offlinePreviewStatus || ""
                                        if (page.running) return status || "正在进行离线联合预检…"
                                        var result = page.report
                                        if (result.ok === true) {
                                            var seconds = result.totalDurationSec
                                            return "离线预检通过 · 总工时 " +
                                                   (typeof seconds === "number" && isFinite(seconds) && seconds >= 0
                                                    ? seconds.toFixed(2) + " s" : "未知") + "\n" + status
                                        }
                                        return [status, result.error !== status ? result.error : ""].filter(Boolean).join("\n")
                                               || "暂无有效预检报告"
                                    }
                                    onTextChanged: reportView.contentY = 0
                                }
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8 * UiMetrics.uiScale
                        MetricCard { label: "轨迹点数"; value: PlanningController.trajectoryPoints.toString(); unit: "" }
                        MetricCard { label: "路径长度"; value: PlanningController.pathLengthM.toFixed(1); unit: "m" }
                        MetricCard { label: "预计时间"; value: PlanningController.pathTimeKnown ? PlanningController.estimatedTimeSec.toFixed(0) : "--"; unit: PlanningController.pathTimeKnown ? "s" : "" }
                    }

                    Text {
                        Layout.fillWidth: true
                        text: page.demo ? "演示轨迹统计 · 确认后仅进入界面演示"
                              : "离线工艺路径统计 · 联合预检仅用于离线分析，不授予运动许可，不下发设备指令。"
                        color: Theme.statusWarning
                        wrapMode: Text.Wrap
                        font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                    }
                    TechButton {
                        text: "确认演示预览"
                        Layout.preferredWidth: ((180) * UiMetrics.uiScale)
                        visible: page.demo
                        enabled: !page.running && WorkflowController.currentStep === 4 && !WorkflowController.busy
                        onClicked: previewDialog.open()
                    }
                }
            }
            OfflineParameterPanel {}
            OfflineModelPanel {}
            OfflineCollisionPanel {}
            TimedSimulationPanel {}
        }
    }
    ConfirmDialog {
        id: previewDialog
        parent: Overlay.overlay
        dialogTitle: "确认演示预览"
        message: "本操作仅确认演示轨迹统计，不代表真实碰撞检测通过；后续仅进行界面执行演示。"
        onAccepted: if (page.demo && !page.running) WorkflowController.confirmPreview()
    }
}
