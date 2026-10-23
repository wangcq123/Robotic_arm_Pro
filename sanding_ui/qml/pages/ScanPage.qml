import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import "../components"

Item {
    id: scanPage
    property string cameraMessage: ""

    Connections {
        target: CameraController
        function onCameraError(code, message) { scanPage.cameraMessage = message }
        function onCaptureCompleted() { scanPage.cameraMessage = "" }
        function onPointCloudSaved(filePath) { scanPage.cameraMessage = "点云已保存：" + filePath }
    }

    FilePickerDialog {
        id: pointCloudDialog
        dialogTitle: "选择点云文件"
        nameFilters: ["*.ply", "*"]
        selectExisting: true
        startFolder: (typeof AppDataDir === "string") ? AppDataDir : ""
        onFileAccepted: CameraController.loadPointCloud(fileUrl)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 12 * UiMetrics.uiScale

        PageHeader { title: "工件扫描"; subtitle: "SCAN" }

        Flow {
            Layout.fillWidth: true
            spacing: 8 * UiMetrics.uiScale

            MetricCard { label: "原始点数"; value: CameraController.pointCloudCount.toString(); unit: "" }
            MetricCard { label: "覆盖率"; value: PerceptionController.workpieceLocated ? (PerceptionController.coverageRatio * 100).toFixed(0) : "—"; unit: "%" }
            MetricCard { label: "处理时间"; value: PerceptionController.workpieceLocated ? PerceptionController.processingTimeMs.toFixed(0) : "—"; unit: "ms" }
        }

        TechCard {
            Layout.fillWidth: true
            Layout.fillHeight: true
            cardColorTop: Theme.bgCardTop
            cardColorBottom: Theme.bgCardBottom
            clip: true

            Image {
                id: previewImage
                anchors.fill: parent
                anchors.margins: ((12) * UiMetrics.uiScale)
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
                anchors.margins: ((16) * UiMetrics.uiScale)
                text: "按住鼠标滚轮拖动旋转 · 双击滚轮恢复视角"
                color: Theme.textSecondary
                font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
            }

            Text {
                anchors.centerIn: parent
                visible: CameraController.frameSource === ""
                text: scanPage.cameraMessage !== ""
                      ? scanPage.cameraMessage
                      : (CameraController.connected ? "等待相机采集..." : "请先连接相机")
                color: Theme.textDisabled
                font.pixelSize: ((Theme.fontSizeNormal) * UiMetrics.uiScale)
                wrapMode: Text.WordWrap
                width: parent.width * 0.8
                horizontalAlignment: Text.AlignHCenter
            }

            Rectangle {
                visible: CameraController.connected
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.margins: ((12) * UiMetrics.uiScale)
                width: connectionText.implicitWidth + ((16) * UiMetrics.uiScale)
                height: connectionText.implicitHeight + ((8) * UiMetrics.uiScale)
                radius: ((Theme.radiusSmall) * UiMetrics.uiScale)
                color: Theme.bgHudOverlay
                border.color: Theme.accent
                border.width: 1

                Text {
                    id: connectionText
                    anchors.centerIn: parent
                    text: CameraController.deviceName + "  •  " + CameraController.ipAddress
                    color: Theme.statusNormal
                    font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                }
            }
        }

        Flow {
            Layout.fillWidth: true
            spacing: 8 * UiMetrics.uiScale
            Text {
                text: "相机 " + CameraController.ipAddress + (CameraController.parametersApplied ? " · 参数已用于采集" : " · 参数待采集验证")
                color: Theme.textSecondary
                font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                Layout.alignment: Qt.AlignVCenter
            }
            TechButton {
                text: CameraController.cameraState === "DISCONNECTING" ? "断开中..."
                      : (CameraController.cameraState === "CONNECTING" ? "取消连接"
                      : (CameraController.connected ? "断开相机" : "连接相机"))
                Layout.preferredHeight: Theme.heightControlPrimary * UiMetrics.uiScale
                enabled: CameraController.cameraState !== "DISCONNECTING"
                onClicked: (CameraController.connected || CameraController.cameraState === "CONNECTING")
                           ? CameraController.disconnectCamera()
                           : CameraController.connectCamera()
            }
            TechButton {
                text: "触发采集"
                Layout.preferredHeight: Theme.heightControlPrimary * UiMetrics.uiScale
                enabled: CameraController.connected && !CameraController.busy
                onClicked: CameraController.triggerCapture()
            }
            TechButton {
                text: CameraController.cameraState === "CONTINUOUS" ? "停止视频" : "连续预览"
                Layout.preferredHeight: Theme.heightControlPrimary * UiMetrics.uiScale
                enabled: CameraController.connected && (CameraController.cameraState === "CONTINUOUS" || !CameraController.busy)
                onClicked: CameraController.cameraState === "CONTINUOUS"
                           ? CameraController.stopContinuousCapture()
                           : CameraController.startContinuousCapture()
            }
            TechButton {
                text: "加载点云"
                Layout.preferredHeight: Theme.heightControlPrimary * UiMetrics.uiScale
                enabled: !CameraController.busy
                onClicked: pointCloudDialog.open()
            }
            TechButton {
                text: "保存点云"
                Layout.preferredHeight: Theme.heightControlPrimary * UiMetrics.uiScale
                enabled: CameraController.pointCloudCount > 0
                         && !CameraController.busy
                onClicked: CameraController.savePointCloud("")
            }
        }
    }
}
