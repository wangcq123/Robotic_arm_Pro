import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import "pages"
import "components"
import "dialogs"
ApplicationWindow {
    id: rootWindow
    visible: true
    width: 1280
    height: 800
    minimumWidth: 1024
    minimumHeight: 640
    title: "机械臂免示教打磨系统"

    // Compute UI scale
    Component.onCompleted: {
        UiMetrics.uiScale = UiMetrics.computeScale(width, height)
    }
    onWidthChanged:  UiMetrics.uiScale = UiMetrics.computeScale(width, height)
    onHeightChanged: UiMetrics.uiScale = UiMetrics.computeScale(width, height)

    // Narrow mode for sidebar
    readonly property bool narrowMode: width < 1050
    readonly property bool ultraWide: width >= 1920

    // ── Main layout ─────────────────────
    color: Theme.bgMain

    // 背景氛围光晕（参考科技感界面：深蓝黑底 + 蓝青霓虹光）
    TechGlow {
        anchors.fill: parent
        glowColor: Theme.accent
        centerX: parent.width * 0.62
        centerY: parent.height * 0.38
        maxRadius: parent.width * 0.55
        innerAlpha: 0.10
    }
    TechGlow {
        anchors.fill: parent
        glowColor: Theme.accentDeep
        centerX: parent.width * 0.25
        centerY: parent.height * 1.05
        maxRadius: parent.width * 0.6
        innerAlpha: 0.16
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Top status bar
        TopStatusBar {
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.heightTopBar * UiMetrics.uiScale
        }

        // Middle area
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // Left navigation
            SideNavigation {
                id: sideNav
                Layout.fillHeight: true
                Layout.preferredWidth: rootWindow.narrowMode
                    ? 72 * UiMetrics.uiScale
                    : 180 * UiMetrics.uiScale
            }

            // Central work area
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: "transparent"

                // Engineering grid, glowing slightly toward the center.
                Canvas {
                    anchors.fill: parent
                    opacity: 0.16
                    onPaint: {
                        var ctx = getContext("2d")
                        ctx.clearRect(0, 0, width, height)
                        ctx.strokeStyle = Theme.borderMuted
                        ctx.lineWidth = 1
                        var gap = 32 * UiMetrics.uiScale
                        for (var x = 0; x < width; x += gap) {
                            ctx.beginPath(); ctx.moveTo(x, 0); ctx.lineTo(x, height); ctx.stroke()
                        }
                        for (var y = 0; y < height; y += gap) {
                            ctx.beginPath(); ctx.moveTo(0, y); ctx.lineTo(width, y); ctx.stroke()
                        }
                    }
                }

                // 中央区顶部细发光框线（科技感取景框）
                Rectangle {
                    anchors.fill: parent
                    color: "transparent"
                    border.color: Theme.accent
                    border.width: 1
                    opacity: 0.12
                    radius: 4 * UiMetrics.uiScale
                }

                StackLayout {
                    id: contentStack
                    anchors.fill: parent
                    anchors.margins: Theme.space12 * UiMetrics.uiScale
                    currentIndex: sideNav.currentIndex

                    DashboardPage {}
                    CalibrationPage {}
                    ScanPage {}
                    RegionPlanningPage {}
                    SimulationPage {}
                    ExecutionPage {}
                    RecordPage {}
                    SettingsPage {}
                }
            }

            // 七步流程在所有分辨率和业务页面保持可见。
            ProcessStepBar {
                objectName: "workflowPanel"
                Layout.fillHeight: true
                Layout.preferredWidth: 248 * UiMetrics.uiScale
            }
        }

        // Bottom alarm bar
        AlarmBar {
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.heightStatusBar * UiMetrics.uiScale
        }
    }

    Connections {
        target: WorkflowController
        function onPageRequested(page) { sideNav.currentIndex = page }
    }
}
