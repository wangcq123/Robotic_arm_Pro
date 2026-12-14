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

    Component.onCompleted: UiMetrics.uiScale = UiMetrics.computeScale(width, height)
    onWidthChanged: UiMetrics.uiScale = UiMetrics.computeScale(width, height)
    onHeightChanged: UiMetrics.uiScale = UiMetrics.computeScale(width, height)

    readonly property bool narrowMode: width < 1100
    readonly property bool ultraWide: width >= 1920

    color: Theme.bgCanvas

    TechGlow {
        anchors.fill: parent
        glowColor: Theme.primaryBlue
        centerX: parent.width * 0.62
        centerY: parent.height * 0.38
        maxRadius: parent.width * 0.55
        innerAlpha: 0.06
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        TopStatusBar {
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.heightTopBar * UiMetrics.uiScale
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            SideNavigation {
                id: sideNav
                Layout.fillHeight: true
                Layout.preferredWidth: rootWindow.narrowMode
                                       ? 72 * UiMetrics.uiScale
                                       : 176 * UiMetrics.uiScale
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: "transparent"

                Canvas {
                    anchors.fill: parent
                    opacity: 0.22
                    onPaint: {
                        var ctx = getContext("2d")
                        ctx.clearRect(0, 0, width, height)
                        ctx.strokeStyle = Theme.borderMuted
                        ctx.lineWidth = 1
                        var gap = 32 * UiMetrics.uiScale
                        for (var x = 0; x < width; x += gap) {
                            ctx.beginPath()
                            ctx.moveTo(x, 0)
                            ctx.lineTo(x, height)
                            ctx.stroke()
                        }
                        for (var y = 0; y < height; y += gap) {
                            ctx.beginPath()
                            ctx.moveTo(0, y)
                            ctx.lineTo(width, y)
                            ctx.stroke()
                        }
                    }
                }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: Theme.space12 * UiMetrics.uiScale
                    spacing: Theme.space12 * UiMetrics.uiScale

                    ProcessStepBar {
                        id: workflowPanel
                        objectName: "workflowPanel"
                        Layout.fillWidth: true
                        Layout.preferredHeight: 72 * UiMetrics.uiScale
                    }

                    StackLayout {
                        id: contentStack
                        Layout.fillWidth: true
                        Layout.fillHeight: true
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
            }
        }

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
