import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

Rectangle {
    id: topBar
    color: "#020B17"
    border.color: Theme.divider
    border.width: 1

    property date currentTime: new Date()
    Timer { interval: 1000; running: true; repeat: true; onTriggered: topBar.currentTime = new Date() }

    // 顶部细高光线
    Rectangle {
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        height: 1; color: Theme.accent; opacity: 0.3
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Item {
            Layout.fillWidth: true; Layout.preferredHeight: 54 * UiMetrics.uiScale

            // ── 公司 Logo ──
            Item {
                id: companyLogoBlock
                anchors.left: parent.left
                anchors.leftMargin: 10 * UiMetrics.uiScale
                anchors.verticalCenter: parent.verticalCenter
                height: parent.height * 0.72
                width: height * 2.83   // 原图宽高比 283:100

                Rectangle {
                    anchors.fill: parent
                    radius: 3 * UiMetrics.uiScale
                    color: "#F7F9FB"
                }
                Image {
                    anchors.fill: parent
                    anchors.margins: 2 * UiMetrics.uiScale
                    source: "qrc:/images/company_logo.png"
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                    mipmap: true
                }
            }

            // ── 机械臂 Logo（移动到公司 Logo 右侧）──
            Item {
                id: logoBlock
                anchors.left: companyLogoBlock.right
                anchors.leftMargin: 10 * UiMetrics.uiScale
                anchors.verticalCenter: parent.verticalCenter
                height: parent.height * 0.98
                width: height * 1.37   // 图片原始宽高比 172:126

                // 光晕层
                Rectangle {
                    anchors.fill: parent
                    radius: 8 * UiMetrics.uiScale
                    color: Theme.accent
                    opacity: 0.14
                }
                Image {
                    anchors.fill: parent
                    source: "qrc:/images/robot_arm_logo.png"
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                }
            }

            // ── 任务信息（左侧，Logo 旁）──
            Text {
                anchors.left: logoBlock.right; anchors.leftMargin: 14 * UiMetrics.uiScale
                anchors.right: systemTitle.left; anchors.rightMargin: 18 * UiMetrics.uiScale
                anchors.verticalCenter: parent.verticalCenter
                text: "任务：" + (TaskManager.taskId || "--") + "      工件：" + (TaskManager.workpieceModel || "--")
                color: Theme.textSecondary; font.pixelSize: ((13) * UiMetrics.uiScale)
                elide: Text.ElideRight
            }

            // ── 标题（整栏水平居中）──
            ColumnLayout {
                id: systemTitle
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.verticalCenter: parent.verticalCenter
                spacing: 0
                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: "机械臂免示教打磨系统"
                    color: "#F2FAFF"; font.bold: true; font.letterSpacing: 6
                    font.pixelSize: ((26) * UiMetrics.uiScale)
                    style: Text.Sunken
                    styleColor: "#6600C8FF"
                }
                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: "ROBOT ARM GRINDING SYSTEM"
                    color: "#8FC3E6"; font.letterSpacing: 4
                    font.pixelSize: ((10) * UiMetrics.uiScale)
                }
            }

            // ── 操作员/时间 ──
            Text {
                anchors.right: parent.right; anchors.rightMargin: 18 * UiMetrics.uiScale
                anchors.verticalCenter: parent.verticalCenter
                text: "操作员  " + (TaskManager.operatorName || "Admin")
                      + "    ◷  " + Qt.formatDateTime(topBar.currentTime, "yyyy-MM-dd  HH:mm:ss")
                color: Theme.textSecondary; font.pixelSize: ((13) * UiMetrics.uiScale)
            }
        }

        // 渐变发光分隔线
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#00C8FF" }
                GradientStop { position: 0.5; color: "#5500C8FF" }
                GradientStop { position: 1.0; color: "#00000000" }
            }
        }

        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: true
            Layout.leftMargin: 350 * UiMetrics.uiScale
            Layout.rightMargin: 350 * UiMetrics.uiScale
            spacing: 18 * UiMetrics.uiScale

            Item { Layout.fillWidth: true }
            RowLayout {
            spacing: 16 * UiMetrics.uiScale
            Layout.alignment: Qt.AlignVCenter

            DeviceIndicator {
                label: "机器人"
                status: MachineController.connected ? 1 : 0
            }
            DeviceIndicator {
                label: "相机"
                status: CameraController.connected ? 1 : 0
            }
            DeviceIndicator {
                label: "力控"
                status: ForceController.connected ? 1 : 0
            }
            DeviceIndicator {
                label: "主轴"
                status: 0
            }
            DeviceIndicator {
                label: "安全门"
                status: SafetyController.safetyDoorClosed ? 1 : 0
            }
            DeviceIndicator {
                label: "急停"
                status: SafetyController.estopReleased ? 1 : 0
            }
            }
            Item { Layout.fillWidth: true }
            }
        }
}
