import QtQuick 2.12
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.12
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
    readonly property bool hideRightPanel: width < 1150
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
        glowColor: "#0A4FA8"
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
            Layout.preferredHeight: 86 * UiMetrics.uiScale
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
                        ctx.strokeStyle = "#0C3D65"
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
                    anchors.margins: 10 * UiMetrics.uiScale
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

            // Right parameter panel
            Loader {
                id: rightPanelLoader
                Layout.fillHeight: true
                Layout.preferredWidth: rootWindow.hideRightPanel
                    ? 0 : 238 * UiMetrics.uiScale
                visible: !rootWindow.hideRightPanel
                sourceComponent: rightPanel
            }
        }

        // Bottom alarm bar
        AlarmBar {
            Layout.fillWidth: true
            Layout.preferredHeight: 36 * UiMetrics.uiScale
        }
    }

    // ── Right panel component ──────────
    Component {
        id: rightPanel
        Rectangle {
            color: Theme.bgPanel1
            border.color: Theme.divider
            border.width: 1

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 10 * UiMetrics.uiScale
                spacing: 10 * UiMetrics.uiScale

                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        text: "参数面板"
                        color: Theme.textPrimary
                        font.bold: true
                        font.pixelSize: UiMetrics.scaled(17)
                        style: Text.Sunken
                        styleColor: "#4D00C8FF"
                    }
                    Item { Layout.fillWidth: true }
                    Text { text: "☷"; color: Theme.accent; font.pixelSize: UiMetrics.scaled(18) }
                }

                TechCard {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 246 * UiMetrics.uiScale
                    cardColorTop: "#0B2844"
                    cardColorBottom: "#051426"
                    cornerMark: true
                    clip: true
                    ColumnLayout {
                        id: systemParametersColumn
                        anchors.fill: parent
                        anchors.margins: 12 * UiMetrics.uiScale
                        spacing: 10 * UiMetrics.uiScale
                        Text {
                            text: "⌁  系统参数"
                            color: Theme.textSecondary
                            font.pixelSize: UiMetrics.scaled(14)
                        }
                        Repeater {
                            model: [
                                ["速度倍率", "100  %", 0.82], ["力控阈值", "30.0  N", 0],
                                ["主轴转速", "12000  RPM", 0], ["进给速率", "800  mm/min", 0],
                                ["打磨压力", "20.0  N", 0]
                            ]
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 4 * UiMetrics.uiScale
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8 * UiMetrics.uiScale
                                    Text {
                                        text: modelData[0]
                                        color: Theme.textSecondary
                                        font.pixelSize: UiMetrics.scaled(13)
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        Layout.alignment: Qt.AlignVCenter
                                    }
                                    Rectangle {
                                        Layout.preferredWidth: Math.min(108 * UiMetrics.uiScale,
                                                                        systemParametersColumn.width * 0.48)
                                        Layout.maximumWidth: systemParametersColumn.width * 0.48
                                        Layout.preferredHeight: 26 * UiMetrics.uiScale
                                        Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                                        color: "#061326"
                                        border.color: "#123451"
                                        radius: 4
                                        Text {
                                            anchors.fill: parent
                                            anchors.leftMargin: 5 * UiMetrics.uiScale
                                            anchors.rightMargin: 5 * UiMetrics.uiScale
                                            text: modelData[1]
                                            color: Theme.textPrimary
                                            font.pixelSize: UiMetrics.scaled(13)
                                            horizontalAlignment: Text.AlignHCenter
                                            verticalAlignment: Text.AlignVCenter
                                            elide: Text.ElideRight
                                        }
                                    }
                                }
                                Rectangle {
                                    visible: modelData[2] > 0
                                    Layout.fillWidth: true; height: 5 * UiMetrics.uiScale; radius: height / 2; color: "#03101E"
                                    Rectangle {
                                        width: parent.width * modelData[2]; height: parent.height; radius: height / 2
                                        gradient: Gradient {
                                            GradientStop { position: 0.0; color: Theme.accentDeep }
                                            GradientStop { position: 1.0; color: Theme.accentSoft }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                TechCard {
                    Layout.fillWidth: true; Layout.fillHeight: true
                    cardColorTop: "#0A2440"
                    cardColorBottom: "#051428"
                    cornerMark: true
                    ColumnLayout {
                        anchors.fill: parent; anchors.margins: 12 * UiMetrics.uiScale
                        Text {
                            text: "实时监控"
                            color: Theme.textPrimary; font.bold: true; font.pixelSize: UiMetrics.scaled(15)
                            style: Text.Sunken; styleColor: "#4D00C8FF"
                        }
                        Item {
                            Layout.fillWidth: true; Layout.fillHeight: true
                            Rectangle {
                                anchors.centerIn: parent
                                width: Math.min(parent.width, parent.height) * 0.72
                                height: width; radius: width / 2
                                color: "#03101E"
                                // 圆环霓虹光晕
                                Rectangle {
                                    anchors.fill: parent; anchors.margins: -5 * UiMetrics.uiScale
                                    radius: width / 2; color: "transparent"
                                    border.color: Theme.accent; border.width: 5 * UiMetrics.uiScale
                                    opacity: 0.25
                                }
                                border.width: 4 * UiMetrics.uiScale
                                border.color: "#008EFF"
                                Rectangle { anchors.centerIn: parent; width: parent.width * 0.76; height: width; radius: width/2; color: "#061426"; border.color: Theme.divider }
                                Column { anchors.centerIn: parent; spacing: 2
                                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: "主轴负载"; color: Theme.textSecondary; font.pixelSize: UiMetrics.scaled(12) }
                                    Text {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: "18%"; color: "#BBDDFF"; font.pixelSize: UiMetrics.scaled(30); font.bold: true
                                        style: Text.Sunken; styleColor: "#6600C8FF"
                                    }
                                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: "LOAD"; color: Theme.textDisabled; font.pixelSize: UiMetrics.scaled(10) }
                                }
                            }
                        }

                        // 实时波形曲线
                        Canvas {
                            id: loadWave
                            Layout.fillWidth: true
                            Layout.preferredHeight: 56 * UiMetrics.uiScale

                            property real phase: 0
                            Timer {
                                interval: 80; running: true; repeat: true
                                onTriggered: { loadWave.phase += 0.35; loadWave.requestPaint() }
                            }

                            onPaint: {
                                var ctx = getContext("2d")
                                ctx.clearRect(0, 0, width, height)

                                // 底部基线
                                ctx.strokeStyle = "#2200C8FF"
                                ctx.lineWidth = 1
                                ctx.beginPath(); ctx.moveTo(0, height - 1); ctx.lineTo(width, height - 1); ctx.stroke()

                                // 波形（双层：外发光 + 主线）
                                for (var pass = 0; pass < 2; pass++) {
                                    ctx.beginPath()
                                    ctx.strokeStyle = pass === 0 ? "#3300C8FF" : "#00C8FF"
                                    ctx.lineWidth = pass === 0 ? 4 : 1.6
                                    for (var x = 0; x <= width; x += 2) {
                                        var t = x / width * Math.PI * 6 + loadWave.phase
                                        var y = height * 0.55
                                              + Math.sin(t) * height * 0.18
                                              + Math.sin(t * 2.7 + 1.3) * height * 0.10
                                              + Math.sin(t * 0.6 + 0.5) * height * 0.08
                                        if (x === 0) ctx.moveTo(x, y); else ctx.lineTo(x, y)
                                    }
                                    ctx.stroke()
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
