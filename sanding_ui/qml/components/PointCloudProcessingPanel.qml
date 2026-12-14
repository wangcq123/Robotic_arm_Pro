import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// 点云处理面板：工具栏 + 算子流水线编辑器。
// showToolbar=false 时只作为算子编辑器容器（区域规划页使用，工具栏由页面顶栏承担）。
ColumnLayout {
    id: panel
    objectName: "pointCloudProcessingPanel"
    spacing: Theme.space8 * UiMetrics.uiScale
    property bool showParameters: true
    property bool showToolbar: true
    property bool stageProcessingMode: false
    property real operatorListHeight: 0
    property string message: ""
    Connections {
        target: PerceptionController
        function onProcessingError(code, detail) { panel.message = detail }
        function onProcessingCompleted() { panel.message = "" }
        function onInputChanged() { panel.message = "" }
        function onPointCloudSaved(path) { panel.message = "处理结果已保存" }
    }
    FilePickerDialog {
        id: outputDialog
        dialogTitle: "保存处理点云（文件名以 .ply 或 .pcd 结尾）"
        nameFilters: ["*.ply", "*.pcd"]
        selectExisting: false
        onFileAccepted: PerceptionController.saveProcessedPointCloud(fileUrl)
    }
    Flow {
        visible: panel.showToolbar
        Layout.fillWidth: true
        spacing: Theme.space8 * UiMetrics.uiScale
        Text {
            text: "来源：" + (PerceptionController.inputSource === "online" ? "在线相机" : (PerceptionController.inputSource === "offline" ? "离线文件" : "无输入")) + " · mm"
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
            height: Theme.heightControl * UiMetrics.uiScale
            verticalAlignment: Text.AlignVCenter
        }
        TechButton { objectName: "pointCloudAutoToggle"; text: PerceptionController.autoProcess ? "自动：开" : "自动：关"; primary: PerceptionController.autoProcess; onClicked: PerceptionController.autoProcess = !PerceptionController.autoProcess }
        TechButton { text: "处理点云"; enabled: PerceptionController.inputAvailable && !PerceptionController.busy; onClicked: PerceptionController.startProcessing() }
        TechButton { text: "停止处理"; enabled: PerceptionController.busy || PerceptionController.autoProcess; onClicked: PerceptionController.stopProcessing() }
        TechButton { text: "原始点云"; enabled: PerceptionController.inputAvailable; onClicked: CameraController.showRawPointCloud() }
        TechButton { text: "处理结果"; enabled: PerceptionController.workpieceLocated; onClicked: PerceptionController.showProcessedPointCloud() }
        TechButton { text: PerceptionController.exportBusy ? "保存中…" : "保存结果"; enabled: PerceptionController.workpieceLocated && !PerceptionController.exportBusy; onClicked: outputDialog.open() }
    }
    PointCloudOperatorEditor {
        visible: panel.showParameters
        Layout.fillWidth: true
        maxListHeight: panel.operatorListHeight
        stageProcessingMode: panel.stageProcessingMode
    }
    Text {
        Layout.fillWidth: true
        text: panel.message !== "" ? panel.message : PerceptionController.statusMessage
        wrapMode: Text.Wrap
        color: panel.message !== "" ? Theme.statusWarning : Theme.textSecondary
        font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
    }
}
