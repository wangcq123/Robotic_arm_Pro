import QtQuick 2.12
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.12
import QtQuick.Dialogs 1.2
import "../components"

Item {
    id: scanPage
    property string cameraMessage: ""

    Connections {
        target: CameraController
        onCameraError: scanPage.cameraMessage = message
        onCaptureCompleted: scanPage.cameraMessage = ""
        onPointCloudSaved: scanPage.cameraMessage = "点云已保存：" + filePath
    }

    FileDialog {
        id: pointCloudDialog
        title: "选择点云文件"
        nameFilters: ["如本点云文件 (*.ply)", "所有文件 (*)"]
        selectExisting: true
        selectMultiple: false
        onAccepted: CameraController.loadPointCloud(fileUrl.toString())
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 12 * UiMetrics.uiScale

        PageHeader { title: "工件扫描"; subtitle: "SCAN" }

        Flow {
            Layout.fillWidth: true
            spacing: 8 * UiMetrics.uiScale

            MetricCard { label: "原始点数"; value: CameraController.pointCloudCount.toString(); unit: "" }
            MetricCard { label: "覆盖率"; value: "92"; unit: "%" }
            MetricCard { label: "处理时间"; value: "320"; unit: "ms" }
        }

        TechCard {
            Layout.fillWidth: true
            Layout.fillHeight: true
            cardColorTop: "#0A2440"
            cardColorBottom: "#051428"
            clip: true

            Image {
                id: previewImage
                anchors.fill: parent
                anchors.margins: UiMetrics.scaled(12)
                visible: CameraController.frameSource !== ""
                source: CameraController.frameSource
                fillMode: Image.PreserveAspectFit
                cache: false
                asynchronous: true
            }

            MouseArea {
                id: pointCloudRotationArea
                anchors.fill: previewImage
                enabled: CameraController.pointCloudView
                acceptedButtons: Qt.MiddleButton
                cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                property real previousX: 0
                property real previousY: 0

                onPressed: {
                    previousX = mouse.x
                    previousY = mouse.y
                }
                onPositionChanged: {
                    if (!(mouse.buttons & Qt.MiddleButton)) return
                    CameraController.rotatePointCloud((mouse.x - previousX) * 0.35,
                                                      (mouse.y - previousY) * 0.35)
                    previousX = mouse.x
                    previousY = mouse.y
                }
                onDoubleClicked: CameraController.resetPointCloudView()
            }

            Text {
                visible: CameraController.pointCloudView
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: UiMetrics.scaled(16)
                text: "按住鼠标滚轮拖动旋转 · 双击滚轮恢复视角"
                color: Theme.textSecondary
                font.pixelSize: UiMetrics.scaled(Theme.fontSizeSmall)
            }

            Text {
                anchors.centerIn: parent
                visible: CameraController.frameSource === ""
                text: scanPage.cameraMessage !== ""
                      ? scanPage.cameraMessage
                      : (CameraController.connected ? "等待相机采集..." : "请先连接相机")
                color: Theme.textDisabled
                font.pixelSize: UiMetrics.scaled(Theme.fontSizeNormal)
                wrapMode: Text.WordWrap
                width: parent.width * 0.8
                horizontalAlignment: Text.AlignHCenter
            }

            Rectangle {
                visible: CameraController.connected
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.margins: UiMetrics.scaled(12)
                width: connectionText.implicitWidth + UiMetrics.scaled(16)
                height: connectionText.implicitHeight + UiMetrics.scaled(8)
                radius: UiMetrics.scaled(Theme.radiusSmall)
                color: "#B319212A"
                border.color: Theme.accent
                border.width: 1

                Text {
                    id: connectionText
                    anchors.centerIn: parent
                    text: CameraController.deviceName + "  •  " + CameraController.ipAddress
                    color: Theme.statusNormal
                    font.pixelSize: UiMetrics.scaled(Theme.fontSizeSmall)
                }
            }
        }

        RowLayout {
            spacing: 8 * UiMetrics.uiScale
            Text {
                text: "相机 " + CameraController.ipAddress
                color: Theme.textSecondary
                font.pixelSize: UiMetrics.scaled(Theme.fontSizeSmall)
                Layout.alignment: Qt.AlignVCenter
            }
            TechButton {
                text: CameraController.cameraState === "CONNECTING"
                      ? "连接中..."
                      : (CameraController.connected ? "断开相机" : "连接相机")
                Layout.preferredHeight: 36 * UiMetrics.uiScale
                enabled: CameraController.cameraState !== "CONNECTING"
                onClicked: CameraController.connected
                           ? CameraController.disconnectCamera()
                           : CameraController.connectCamera()
            }
            TechButton {
                text: "触发采集"
                Layout.preferredHeight: 36 * UiMetrics.uiScale
                enabled: CameraController.connected
                onClicked: CameraController.triggerCapture()
            }
            TechButton {
                text: CameraController.cameraState === "CONTINUOUS" ? "停止视频" : "连续预览"
                Layout.preferredHeight: 36 * UiMetrics.uiScale
                enabled: CameraController.connected
                onClicked: CameraController.cameraState === "CONTINUOUS"
                           ? CameraController.stopContinuousCapture()
                           : CameraController.startContinuousCapture()
            }
            TechButton {
                text: "加载点云"
                Layout.preferredHeight: 36 * UiMetrics.uiScale
                enabled: CameraController.cameraState !== "CONNECTING"
                onClicked: pointCloudDialog.open()
            }
            TechButton {
                text: "保存点云"
                Layout.preferredHeight: 36 * UiMetrics.uiScale
                enabled: CameraController.pointCloudCount > 0
                         && CameraController.cameraState !== "CAPTURING"
                onClicked: CameraController.savePointCloud("")
            }
            Item { Layout.fillWidth: true }
        }
    }
}
