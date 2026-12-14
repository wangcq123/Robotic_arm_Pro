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
        function onPointCloudPreviewError(message) { scanPage.cameraMessage = message }
        function onPointCloudSaved(filePath) { scanPage.cameraMessage = "点云已保存：" + filePath }
    }

    FilePickerDialog {
        id: pointCloudDialog
        dialogTitle: "选择点云文件"
        nameFilters: ["*.ply", "*.pcd"]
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
            MetricCard { label: "点数保留率"; value: PerceptionController.workpieceLocated ? (PerceptionController.coverageRatio * 100).toFixed(0) : "—"; unit: "%" }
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
                objectName: "scanPointCloudPreview"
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
                objectName: "scanPointCloudMouseArea"
                anchors.fill: previewImage
                enabled: CameraController.pointCloudView
                acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                preventStealing: true
                cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                property real previousX: 0
                property real previousY: 0

                onPressed: {
                    previousX = mouse.x
                    previousY = mouse.y
                    CameraController.beginPointCloudInteraction()
                }
                onReleased: CameraController.endPointCloudInteraction()
                onCanceled: CameraController.endPointCloudInteraction()
                onPositionChanged: {
                    if (!pressed) return
                    CameraController.rotatePointCloud((mouse.x - previousX) * 0.35,
                                                      (mouse.y - previousY) * 0.35)
                    previousX = mouse.x
                    previousY = mouse.y
                }
                onDoubleClicked: CameraController.resetPointCloudView()
                onWheel: {
                    if (!CameraController.pointCloudView) return
                    CameraController.zoomPointCloud(wheel.angleDelta.y)
                    wheel.accepted = true
                }
            }

            Text {
                visible: CameraController.pointCloudView
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: ((16) * UiMetrics.uiScale)
                text: "左键或中键拖动旋转 · 滚轮缩放 · 双击复位"
                color: Theme.textSecondary
                font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
            }

            Text {
                anchors.centerIn: parent
                visible: CameraController.frameSource === ""
                text: scanPage.cameraMessage !== ""
                      ? scanPage.cameraMessage
                      : (CameraController.pointCloudPreviewBusy ? "正在准备点云预览…"
                         : (CameraController.connected ? "等待相机采集..." : "加载 PLY/PCD 离线点云，或连接相机采集"))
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

        PointCloudProcessingPanel { objectName: "scanProcessingPanel"; Layout.fillWidth: true; showParameters: false }

        Flow {
            Layout.fillWidth: true
            spacing: Theme.space8 * UiMetrics.uiScale
            TechButton {
                text: CameraController.offlineUnit === "m" ? "单位：米" : "单位：毫米"
                primary: CameraController.offlineUnit === "m"
                enabled: !CameraController.busy
                onClicked: CameraController.offlineUnit = CameraController.offlineUnit === "m" ? "mm" : "m"
            }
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
