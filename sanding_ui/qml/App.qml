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
    property int lastNavIndex: 0
    property string navigationNotice: ""

    // 窗口失焦：撤销真实运动授权并请求停止；未确认前不把隐藏页面当作已停止。
    onActiveChanged: {
        if (!active)
            RsiTrajectoryController.notifyControlContextLost("窗口失焦")
    }
    Connections {
        target: RsiTrajectoryController
        function onStatusChanged() {
            if (!RsiTrajectoryController.running)
                rootWindow.navigationNotice = ""
        }
    }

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
    Connections {
        target: sideNav
        function onCurrentIndexChanged() {
            if (rootWindow.lastNavIndex === 1 && sideNav.currentIndex !== 1) {
                RsiTrajectoryController.notifyControlContextLost("导航离开机械臂控制页")
                if (RsiTrajectoryController.running) {
                    // 停止未确认：阻止离开控制页并显示当前停止状态。
                    rootWindow.navigationNotice = RsiTrajectoryController.errorMessage
                    sideNav.currentIndex = 1
                    return
                }
            }
            rootWindow.lastNavIndex = sideNav.currentIndex
        }
    }
    Rectangle {
        objectName: "navigationNotice"
        visible: rootWindow.navigationNotice.length > 0
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: (Theme.heightTopBar + Theme.space8) * UiMetrics.uiScale
        width: Math.min(parent.width - (Theme.heightTopBar + Theme.space8) * UiMetrics.uiScale, 560 * UiMetrics.uiScale)
        height: navigationNoticeText.implicitHeight + 16 * UiMetrics.uiScale
        color: Theme.bgElevated
        border.color: Theme.statusWarning
        border.width: 1
        radius: Theme.radiusSmall * UiMetrics.uiScale
        z: 100
        Text {
            id: navigationNoticeText
            anchors.fill: parent
            anchors.margins: 8 * UiMetrics.uiScale
            text: rootWindow.navigationNotice
            color: Theme.statusWarning
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
        }
    }
}
