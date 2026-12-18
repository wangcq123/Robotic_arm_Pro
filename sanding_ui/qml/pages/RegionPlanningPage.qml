import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import "../components"

Item {
    id: page
    objectName: "regionPlanningPage"
    property int selectedStage: 0
    property int rightTab: 3
    property bool parametersOpen: true
    property string previewMode: "processed"
    property bool showRoi: false
    property bool showNormals: false
    property bool showCandidate: false
    property bool showMissing: false
    property int normalStride: 32
    readonly property bool selectRoi: PlanningController.selectionTool === "roi"
    readonly property bool faceRectTool: PlanningController.selectionTool === "faceRect"
    readonly property bool polygonTool: PlanningController.selectionTool === "facePolygon"
    readonly property bool seedTool: PlanningController.selectionTool === "faceSeed"
    readonly property bool lineTool: PlanningController.selectionTool === "line"
    readonly property bool browseTool: PlanningController.selectionTool === "browse"
    property string selectionErrorText: ""
    // 自动识别搜索范围（来源坐标 mm）；仅约束识别请求，不改写预处理 ROI。
    property bool featureUseSubset: false
    property string featureMinX: "-10"
    property string featureMinY: "-10"
    property string featureMinZ: "-10"
    property string featureMaxX: "100"
    property string featureMaxY: "100"
    property string featureMaxZ: "100"
    property string lineEditAction: "append"
    property int lineEditIndex: -1
    readonly property bool roiSelectionAvailable: PerceptionController.inputAvailable
        && CameraController.pointCloudView && !PerceptionController.busy && !CameraController.busy
    onRoiSelectionAvailableChanged: { if (!roiSelectionAvailable && selectRoi) PlanningController.cancelSelectionTool() }
    onVisibleChanged: { if (!visible && !browseTool) PlanningController.cancelSelectionTool(); if (!visible) selectionErrorText = "" }
    function imagePoint(mx, my) {
        var iw = cloudPreview.paintedWidth, ih = cloudPreview.paintedHeight
        if (iw <= 0 || ih <= 0) return null
        var ox = (cloudPreview.width - iw) / 2, oy = (cloudPreview.height - ih) / 2
        var u = (mx - ox) / iw, v = (my - oy) / ih
        if (u < 0 || u > 1 || v < 0 || v > 1) return null
        return {u: u, v: v}
    }
    // 线目标状态显示：就绪仅表示属性与带宽检查通过，仍需批次确认。
    function targetStateLabel(state, issues) {
        if (state === "CONFIRMED") return "已确认批次"
        if (state === "READY") return "就绪（待批次确认）"
        if (state === "STALE") return "待更新"
        if (state === "INVALID") return "无效"
        if (issues && issues.length > 0) return "草稿 · " + issues
        return "草稿"
    }
    property var report: PerceptionController.qualityReport
    property var settings: PerceptionController.inspectionParameters
    component ActionButton: TechButton {
        padding: 0
        implicitHeight: Theme.heightControl * UiMetrics.uiScale
    }
    function updatePreview() { PerceptionController.showInspectionPreview(previewMode, showRoi, showNormals, showCandidate, showMissing, normalStride) }
    function stageText(state) {
        var names = {PENDING:"待检查", RUNNING:"运行中", SUCCESS:"已完成", PASSED:"已通过", FAILED:"失败", STALE:"待更新", CANCELLING:"取消中", CANCELLED:"已取消"}
        return names[state] || state
    }
    function fields() {
        if(selectedStage===0) return [{key:"sourceFrame",label:"来源坐标系（标识）",stage:0},
            {key:"voxelMm",label:"体素边长 · mm",pre:true}]
        if(selectedStage===1) return [{key:"roiMinX",label:"X 下限 · mm",pre:true},{key:"roiMaxX",label:"X 上限 · mm",pre:true},
            {key:"roiMinY",label:"Y 下限 · mm",pre:true},{key:"roiMaxY",label:"Y 上限 · mm",pre:true},
            {key:"roiMinZ",label:"Z 下限 · mm",pre:true},{key:"roiMaxZ",label:"Z 上限 · mm",pre:true}]
        if(selectedStage===2) return [{key:"statisticalK",label:"统计邻域点数",stage:2},
            {key:"stddevMultiplier",label:"标准差倍数",stage:2},{key:"radiusMm",label:"半径去噪邻域 · mm",pre:true},{key:"minNeighbors",label:"半径内最少邻点",pre:true}]
        if(selectedStage===3) return [{key:"poseX",label:"X · mm",stage:3},{key:"poseY",label:"Y · mm",stage:3},{key:"poseZ",label:"Z · mm",stage:3},
            {key:"poseA",label:"A 绕 Z · °",stage:3},{key:"poseB",label:"B 绕 Y · °",stage:3},{key:"poseC",label:"C 绕 X · °",stage:3}]
        if(selectedStage===4) return [{key:"normalRadiusMm",label:"法向邻域半径 · mm",stage:4},{key:"normalK",label:"最多邻点数",stage:4}]
        if (page.settings.ruleType === "surface_geometry")
            return [{key:"ruleId",label:"当前规则版本",stage:5},{key:"minNormalRatio",label:"最小有效法向比例 · 0–1",stage:5}]
        return [{key:"ruleId",label:"当前规则版本",stage:5},{key:"referenceMinX",label:"参考 X 下限 · mm",stage:5},{key:"referenceMaxX",label:"参考 X 上限 · mm",stage:5},
            {key:"referenceMinY",label:"参考 Y 下限 · mm",stage:5},{key:"referenceMaxY",label:"参考 Y 上限 · mm",stage:5},{key:"referenceZ",label:"参考平面 Z · mm",stage:5},
            {key:"referenceCellMm",label:"面积网格边长上限 · mm",stage:5},{key:"toleranceMm",label:"平面观测容差 · mm",stage:5},
            {key:"minCoverage",label:"最小覆盖率 · 0–1",stage:5},{key:"minNormalRatio",label:"最小有效法向比例 · 0–1",stage:5},{key:"maxResidualMm",label:"最大平面 RMS · mm",stage:5}]
    }
    Connections {
        target: PerceptionController
        function onInspectionChanged() { if(!PerceptionController.busy) page.updatePreview() }
        function onInputChanged() { if(!page.browseTool) PlanningController.cancelSelectionTool() }
    }
    Connections {
        target: PlanningController
        function onSelectionChanged() { page.selectionErrorText = "" }
        function onSelectionError(code, message) { page.selectionErrorText = message }
    }
    FilePickerDialog { id: inputDialog; dialogTitle: "导入点云（先选择源单位）"; nameFilters: ["*.ply", "*.pcd"]; onFileAccepted: CameraController.loadPointCloud(fileUrl) }
    FilePickerDialog { id: outputDialog; dialogTitle: "导出处理结果（source 坐标，mm）"; nameFilters: ["*.ply", "*.pcd"]; selectExisting: false; onFileAccepted: PerceptionController.saveProcessedPointCloud(fileUrl) }
    FilePickerDialog { id: targetSaveDialog; dialogTitle: "保存打磨目标（不含确认批次）"; nameFilters: ["*.json"]; selectExisting: false; onFileAccepted: PlanningController.saveTargetFile(fileUrl) }
    FilePickerDialog { id: targetLoadDialog; dialogTitle: "恢复打磨目标（不恢复确认）"; nameFilters: ["*.json"]; onFileAccepted: PlanningController.loadTargetFile(fileUrl) }
    FilePickerDialog { id: pathSaveDialog; dialogTitle: "保存离线工艺路径（不含确认/运动许可）"; nameFilters: ["*.json"]; selectExisting: false; onFileAccepted: PlanningController.savePathPlanFile(fileUrl) }
    FilePickerDialog { id: pathLoadDialog; dialogTitle: "恢复离线路径预览（同源校验）"; nameFilters: ["*.json"]; onFileAccepted: PlanningController.loadPathPlanFile(fileUrl) }

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.space8 * UiMetrics.uiScale
        PageHeader { title: "区域规划 · 点云处理"; subtitle: "POINT CLOUD PROCESSING" }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space8 * UiMetrics.uiScale
            Text { Layout.fillWidth: true; text: (PerceptionController.inputSource === "offline" ? "离线点云  " : PerceptionController.inputSource === "online" ? "在线相机  " : "尚无点云  ") + CameraController.lastCaptureTime; elide: Text.ElideMiddle; color: Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale }
            ActionButton { objectName: "regionSourceUnit"; text: "源单位 " + CameraController.offlineUnit; implicitWidth: 104 * UiMetrics.uiScale; enabled: !CameraController.busy; onClicked: CameraController.offlineUnit = CameraController.offlineUnit === "mm" ? "m" : "mm"; ToolTip.visible: hovered; ToolTip.text: "仅用于下一次导入，切换后需重新导入并确认来源" }
            ActionButton { objectName: "regionLoadCloud"; text: "导入"; enabled: !CameraController.busy && !PerceptionController.busy; onClicked: inputDialog.open() }
            ActionButton { text: "导出"; enabled: PerceptionController.workpieceLocated && !PerceptionController.exportBusy; onClicked: outputDialog.open() }
            ActionButton { text: page.parametersOpen ? "收起参数" : "展开参数"; onClicked: page.parametersOpen = !page.parametersOpen }
        }

        Flow {
            objectName: "regionStageBar"
            Layout.fillWidth: true
            spacing: Theme.space4 * UiMetrics.uiScale
            Repeater {
                objectName: "regionStageRepeater"
                model: PerceptionController.stages
                ActionButton {
                    objectName: "regionStage" + index
                    implicitWidth: 112 * UiMetrics.uiScale
                    text: modelData.label
                    contentItem: Column {
                        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: (index+1)+" "+modelData.label; color: page.selectedStage===index ? Theme.primaryCyan : Theme.textPrimary; font.pixelSize: Theme.fontSizeNormal * UiMetrics.uiScale; elide: Text.ElideRight }
                        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: modelData.state==="PENDING" && index<5 ? "待处理 / 待检查" : page.stageText(modelData.state); color: modelData.state==="FAILED" ? Theme.statusWarning : Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale }
                    }
                    ToolTip.visible: hovered
                    ToolTip.text: modelData.label+" · "+page.stageText(modelData.state)+" · "+modelData.points+" 点 · "+Number(modelData.elapsedMs).toFixed(1)+" ms"
                    implicitHeight: 48 * UiMetrics.uiScale
                    primary: page.selectedStage === index
                    onClicked: { page.selectedStage = index; page.rightTab = 0; page.parametersOpen = true }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: true
            spacing: Theme.space12 * UiMetrics.uiScale
            TechCard {
                Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumWidth: 0
                                Item {
                    id: previewHost
                    anchors.fill: parent
                    anchors.margins: Theme.space8 * UiMetrics.uiScale

                    Rectangle {
                        id: previewSquare
                        width: Math.min(previewHost.width, previewHost.height)
                        height: width
                        anchors.centerIn: parent
                        color: Theme.bgCanvas; clip: true
                        onWidthChanged: CameraController.setPointCloudViewport(width,height)
                        onHeightChanged: CameraController.setPointCloudViewport(width,height)
                        Image { id: cloudPreview; objectName: "regionCloudPreview"; anchors.fill: parent; source: CameraController.pointCloudView ? CameraController.frameSource : ""; fillMode: Image.PreserveAspectFit; asynchronous: true; cache: false }
                        Canvas {
                            id: polygonCanvas
                            objectName: "regionPolygonOverlay"
                            anchors.fill: parent
                            visible: page.polygonTool && PlanningController.polygonPointCount > 0
                            onWidthChanged: requestPaint()
                            onHeightChanged: requestPaint()
                            onPaint: {
                                var ctx = getContext("2d")
                                ctx.clearRect(0, 0, width, height)
                                var iw = cloudPreview.paintedWidth, ih = cloudPreview.paintedHeight
                                if (iw <= 0 || ih <= 0) return
                                var ox = (cloudPreview.width - iw) / 2, oy = (cloudPreview.height - ih) / 2
                                var pts = PlanningController.polygonPoints
                                if (pts.length < 1) return
                                ctx.strokeStyle = Theme.primaryCyan
                                ctx.fillStyle = Theme.primaryCyan
                                ctx.lineWidth = 2
                                ctx.beginPath()
                                for (var i = 0; i < pts.length; ++i) {
                                    var x = ox + pts[i][0] * iw, y = oy + pts[i][1] * ih
                                    if (i === 0) ctx.moveTo(x, y); else ctx.lineTo(x, y)
                                }
                                if (pts.length >= 3) ctx.closePath()
                                ctx.stroke()
                                for (var j = 0; j < pts.length; ++j)
                                    ctx.fillRect(ox + pts[j][0] * iw - 3, oy + pts[j][1] * ih - 3, 6, 6)
                            }
                            Connections {
                                target: PlanningController
                                function onSelectionChanged() { polygonCanvas.requestPaint() }
                            }
                            Connections {
                                target: CameraController
                                function onFrameSourceChanged() { polygonCanvas.requestPaint() }
                            }
                        }
                        MouseArea {
                            objectName: "regionPointCloudMouseArea"
                            anchors.fill: cloudPreview; enabled: CameraController.pointCloudView
                            acceptedButtons: Qt.LeftButton | Qt.MiddleButton; preventStealing: true
                            cursorShape: (page.selectRoi || page.faceRectTool || page.polygonTool || page.seedTool || page.lineTool) ? Qt.CrossCursor : pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                            property real previousX: 0; property real previousY: 0
                            property real selectionX: 0; property real selectionY: 0
                            onPressed: {
                                previousX=mouse.x; previousY=mouse.y; selectionX=mouse.x; selectionY=mouse.y
                                if(page.browseTool) CameraController.beginPointCloudInteraction()
                            }
                            onReleased: {
                                var mode = PlanningController.selectionTool
                                var moved = Math.abs(mouse.x-selectionX)>4 || Math.abs(mouse.y-selectionY)>4
                                CameraController.endPointCloudInteraction()
                                if(mode === "roi") {
                                    if(moved) CameraController.selectPointCloudRoi(selectionX/width,selectionY/height,mouse.x/width,mouse.y/height)
                                    PlanningController.cancelSelectionTool()
                                } else if(mode === "faceRect") {
                                    var a = page.imagePoint(selectionX, selectionY)
                                    var b = page.imagePoint(mouse.x, mouse.y)
                                    if(moved && a && b) {
                                        if(!PlanningController.submitRectangleSelection(a.u,a.v,b.u,b.v,CameraController.pointCloudFrameId))
                                            page.selectionErrorText = "矩形选面请求被拒绝，请等待预览完成或缩小范围"
                                    } else {
                                        page.selectionErrorText = moved ? "框选超出图像内容区" : "矩形范围过小，请拖出更大的选区"
                                    }
                                    if(PlanningController.selectionTool === "faceRect") PlanningController.cancelSelectionTool()
                                } else if(mode === "facePolygon") {
                                    if(moved) return
                                    var v = page.imagePoint(mouse.x, mouse.y)
                                    if(v) PlanningController.addPolygonPoint(v.u, v.v)
                                    else page.selectionErrorText = "顶点位于图像留白内，请选择可见点云表面"
                                } else if(mode === "faceSeed") {
                                    if(moved) return
                                    var s = page.imagePoint(mouse.x, mouse.y)
                                    if(s) PlanningController.expandFromSeed(s.u, s.v, CameraController.pointCloudFrameId)
                                    else page.selectionErrorText = "点击位置在图像留白内，请选择可见点云表面"
                                } else if(mode === "line") {
                                    if(moved) return
                                    var p = page.imagePoint(mouse.x, mouse.y)
                                    if(p) {
                                        if(page.lineEditAction === "insert" && page.lineEditIndex >= 0)
                                            PlanningController.insertLinePoint(page.lineEditIndex, p.u, p.v, CameraController.pointCloudFrameId)
                                        else if(page.lineEditAction === "move" && page.lineEditIndex >= 0)
                                            PlanningController.moveLinePoint(page.lineEditIndex, p.u, p.v, CameraController.pointCloudFrameId)
                                        else
                                            PlanningController.addLinePoint(p.u, p.v, CameraController.pointCloudFrameId)
                                        page.lineEditAction = "append"
                                    } else page.selectionErrorText = "点击位置在图像留白内，请选择可见点云表面"
                                }
                            }
                            onCanceled: {
                                if(!page.browseTool) PlanningController.cancelSelectionTool()
                                CameraController.endPointCloudInteraction()
                            }
                            onPositionChanged: {
                                if(!pressed) return
                                if(!page.browseTool) { previousX=mouse.x; previousY=mouse.y; return }
                                if(mouse.modifiers & Qt.ShiftModifier) CameraController.panPointCloud((mouse.x-previousX)/width,(mouse.y-previousY)/height)
                                else CameraController.rotatePointCloud((mouse.x-previousX)*0.35,(mouse.y-previousY)*0.35)
                                previousX=mouse.x; previousY=mouse.y
                            }
                            Rectangle {
                                visible: (page.selectRoi || page.faceRectTool) && parent.pressed
                                x: Math.min(parent.selectionX,parent.previousX); y: Math.min(parent.selectionY,parent.previousY)
                                width: Math.abs(parent.previousX-parent.selectionX); height: Math.abs(parent.previousY-parent.selectionY)
                                color: Theme.primaryCyanSoft; border.color: Theme.primaryCyan
                            }
                            onDoubleClicked: {
                                if(page.browseTool) CameraController.resetPointCloudView()
                                else if(page.polygonTool) PlanningController.finishPolygonSelection(CameraController.pointCloudFrameId)
                            }
                            onWheel: { CameraController.zoomPointCloud(wheel.angleDelta.y); wheel.accepted=true }
                        }
                        Text { anchors.centerIn: parent; width: parent.width - Theme.space32 * UiMetrics.uiScale; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; visible: !PerceptionController.inputAvailable; text: "导入 PLY / PCD，或在工件扫描页采集点云\n确认源单位与坐标后开始处理"; color: Theme.textDisabled; font.pixelSize: Theme.fontSizeNormal * UiMetrics.uiScale }
                        Text { anchors.left: parent.left; anchors.top: parent.top; anchors.margins: Theme.space8 * UiMetrics.uiScale; text: "坐标 " + page.report.frameId + " · mm（源 " + CameraController.pointCloudUnit + "）· R" + page.report.revision + "\n预览采样 " + CameraController.pointCloudPreviewStatistics.renderedPoints + " 点"; color: Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale }
                        Text { anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: Theme.space8 * UiMetrics.uiScale; text: page.lineTool ? "点击可见前表面添加控制点 · 完成或取消" : page.seedTool ? "点击可见表面种子点 · 自动有界扩展" : page.polygonTool ? "依次点击顶点 · 闭合或取消 · 至少三个顶点" : page.faceRectTool ? "拖动框选可见前表面 · 松开返回浏览" : page.selectRoi ? "拖动框选一次 · 松开恢复浏览" : "拖动旋转 · Shift 拖动平移 · 滚轮缩放"; color: Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale }
                    }
                }
            }
            TechCard {
                objectName: "regionParameterCard"
                visible: page.parametersOpen
                Layout.preferredWidth: Math.min(320 * UiMetrics.uiScale, page.width * 0.38)
                Layout.minimumWidth: 248 * UiMetrics.uiScale
                Layout.fillHeight: true
                clip: true
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: Theme.space12 * UiMetrics.uiScale
                    spacing: Theme.space8 * UiMetrics.uiScale


                                        RowLayout {
                        Layout.fillWidth: true; spacing: Theme.space4 * UiMetrics.uiScale
                        ActionButton { objectName: "regionTabOverview"; Layout.fillWidth: true; implicitWidth: 0; text: "步骤"; primary: page.rightTab===0; onClicked: page.rightTab=0 }
                        ActionButton { objectName: "regionTabPipeline"; Layout.fillWidth: true; implicitWidth: 0; text: "算子"; primary: page.rightTab===1; onClicked: page.rightTab=1 }
                        ActionButton { objectName: "regionTabTools"; Layout.fillWidth: true; implicitWidth: 0; text: "操作"; primary: page.rightTab===3; onClicked: page.rightTab=3 }
                        ActionButton { objectName: "regionTabTargets"; Layout.fillWidth: true; implicitWidth: 0; text: "目标"; primary: page.rightTab===2; onClicked: page.rightTab=2 }
                    }
                    ScrollView {
                        id: regionToolsScroll
                        objectName: "regionToolsScroll"
                        visible: page.rightTab === 3
                        Layout.fillWidth: true; Layout.fillHeight: true; clip: true
                        contentWidth: availableWidth
                        ColumnLayout {
                            width: regionToolsScroll.availableWidth
                            spacing: Theme.space4 * UiMetrics.uiScale
ColumnLayout {
                        objectName: "regionControls"
                        Layout.fillWidth: true
                        spacing: Theme.space4 * UiMetrics.uiScale

                    Flow {
                        objectName: "regionSelectionTools"
                        Layout.fillWidth: true
                        spacing: Theme.space4 * UiMetrics.uiScale
                        ActionButton { objectName: "regionToolBrowse"; text: "浏览"; primary: page.browseTool; implicitWidth: 64 * UiMetrics.uiScale; onClicked: PlanningController.cancelSelectionTool() }
                        ActionButton { objectName: "regionSelectRoi"; text: "框选 ROI"; primary: page.selectRoi; implicitWidth: 96 * UiMetrics.uiScale; checkable: false; enabled: page.roiSelectionAvailable; onClicked: page.selectRoi ? PlanningController.cancelSelectionTool() : PlanningController.beginSelectionTool("roi") }
                        ActionButton { objectName: "regionToolFaceRect"; text: "矩形选面"; primary: page.faceRectTool; implicitWidth: 92 * UiMetrics.uiScale; enabled: PlanningController.faceSelectionAvailable; onClicked: page.faceRectTool ? PlanningController.cancelSelectionTool() : PlanningController.beginSelectionTool("faceRect") }
                        ActionButton { objectName: "regionToolPolygon"; text: "多边形选面"; primary: page.polygonTool; implicitWidth: 104 * UiMetrics.uiScale; enabled: PlanningController.faceSelectionAvailable; onClicked: page.polygonTool ? PlanningController.cancelSelectionTool() : PlanningController.beginSelectionTool("facePolygon") }
                        ActionButton { objectName: "regionToolSeed"; text: "种子选面"; primary: page.seedTool; implicitWidth: 92 * UiMetrics.uiScale; enabled: PlanningController.faceSelectionAvailable; onClicked: page.seedTool ? PlanningController.cancelSelectionTool() : PlanningController.beginSelectionTool("faceSeed") }
                        ActionButton { objectName: "regionToolLine"; text: "手动选线"; primary: page.lineTool; implicitWidth: 92 * UiMetrics.uiScale; enabled: PlanningController.lineSelectionAvailable; onClicked: page.lineTool ? PlanningController.cancelSelectionTool() : PlanningController.beginSelectionTool("line") }
                        ActionButton { objectName: "regionPolygonFinish"; text: "闭合"; visible: page.polygonTool; implicitWidth: 64 * UiMetrics.uiScale; enabled: PlanningController.polygonPointCount >= 3; onClicked: PlanningController.finishPolygonSelection(CameraController.pointCloudFrameId) }
                        ActionButton { objectName: "regionPolygonUndo"; text: "撤销"; visible: page.polygonTool; implicitWidth: 64 * UiMetrics.uiScale; enabled: PlanningController.polygonPointCount > 0; onClicked: PlanningController.undoLastPolygonPoint() }
                        ActionButton { objectName: "regionLineFinish"; text: page.lineFitBusy ? "校验中" : "完成"; visible: page.lineTool; implicitWidth: 64 * UiMetrics.uiScale; enabled: PlanningController.selectionPointCount >= 2 && !PlanningController.lineFitBusy; onClicked: PlanningController.finishSelectionTool() }
                        ActionButton { objectName: "regionLineUndo"; text: "撤销"; visible: page.lineTool; implicitWidth: 64 * UiMetrics.uiScale; enabled: PlanningController.selectionPointCount > 0 && !PlanningController.lineFitBusy; onClicked: PlanningController.undoLastLinePoint() }
                        ActionButton { objectName: "regionToolCancel"; text: "取消"; visible: !page.browseTool; implicitWidth: 64 * UiMetrics.uiScale; onClicked: PlanningController.cancelSelectionTool() }
                    }
                    Flow {
                        objectName: "regionCombineTools"
                        Layout.fillWidth: true
                        spacing: Theme.space4 * UiMetrics.uiScale
                        Text { text: "组合"; color: Theme.textLabel; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale; height: Theme.heightControl * UiMetrics.uiScale; verticalAlignment: Text.AlignVCenter }
                        ActionButton { objectName: "regionCombineReplace"; text: "替换"; primary: PlanningController.selectionCombineMode === "replace"; implicitWidth: 64 * UiMetrics.uiScale; onClicked: PlanningController.setSelectionCombineMode("replace") }
                        ActionButton { objectName: "regionCombineAdd"; text: "添加"; primary: PlanningController.selectionCombineMode === "add"; implicitWidth: 64 * UiMetrics.uiScale; onClicked: PlanningController.setSelectionCombineMode("add") }
                        ActionButton { objectName: "regionCombineSubtract"; text: "减去"; primary: PlanningController.selectionCombineMode === "subtract"; implicitWidth: 64 * UiMetrics.uiScale; onClicked: PlanningController.setSelectionCombineMode("subtract") }
                        ActionButton { objectName: "regionCombineExclude"; text: "禁磨区"; primary: PlanningController.selectionCombineMode === "exclude"; implicitWidth: 76 * UiMetrics.uiScale; onClicked: PlanningController.setSelectionCombineMode("exclude") }
                        Text { visible: PlanningController.exclusionCount > 0; text: "已记录 " + PlanningController.exclusionCount + " 个禁磨区"; color: Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale; height: Theme.heightControl * UiMetrics.uiScale; verticalAlignment: Text.AlignVCenter }
                        ActionButton { visible: PlanningController.exclusionCount > 0; text: "清除"; implicitWidth: 64 * UiMetrics.uiScale; onClicked: PlanningController.clearExclusions() }
                    }
                    Text {
                        objectName: "regionSelectionHint"
                        Layout.fillWidth: true
                        text: page.selectionErrorText !== "" ? page.selectionErrorText : PlanningController.selectionHint
                        color: page.selectionErrorText !== "" ? Theme.statusWarning : Theme.textSecondary
                        font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                        elide: Text.ElideRight
                        maximumLineCount: 2
                    }
                    ColumnLayout {
                        objectName: "regionLineEditor"
                        visible: page.lineTool
                        Layout.fillWidth: true
                        spacing: Theme.space4 * UiMetrics.uiScale
                        Flow {
                            Layout.fillWidth: true; spacing: Theme.space4 * UiMetrics.uiScale
                            Repeater {
                                model: PlanningController.linePoints
                                ActionButton {
                                    objectName: "regionLinePoint" + index
                                    implicitWidth: 32 * UiMetrics.uiScale
                                    text: String(index + 1)
                                    primary: PlanningController.selectedLinePoint === index
                                    onClicked: PlanningController.selectLinePoint(index)
                                }
                            }
                        }
                        Flow {
                            Layout.fillWidth: true; spacing: Theme.space4 * UiMetrics.uiScale
                            ActionButton { objectName: "regionLineInsert"; text: "插点"; implicitWidth: 64 * UiMetrics.uiScale; enabled: PlanningController.selectedLinePoint >= 0 && !PlanningController.lineFitBusy; primary: page.lineEditAction === "insert"; onClicked: { page.lineEditAction = "insert"; page.lineEditIndex = PlanningController.selectedLinePoint } }
                            ActionButton { objectName: "regionLineMove"; text: "移点"; implicitWidth: 64 * UiMetrics.uiScale; enabled: PlanningController.selectedLinePoint >= 0 && !PlanningController.lineFitBusy; primary: page.lineEditAction === "move"; onClicked: { page.lineEditAction = "move"; page.lineEditIndex = PlanningController.selectedLinePoint } }
                            ActionButton { objectName: "regionLineDelete"; text: "删除"; implicitWidth: 64 * UiMetrics.uiScale; enabled: PlanningController.selectedLinePoint >= 0 && !PlanningController.lineFitBusy; onClicked: PlanningController.removeLinePoint(PlanningController.selectedLinePoint) }
                            ActionButton { objectName: "regionLineReverse"; text: "反向"; implicitWidth: 64 * UiMetrics.uiScale; enabled: PlanningController.selectionPointCount >= 2 && !PlanningController.lineFitBusy; onClicked: PlanningController.reverseLine() }
                            InspectionToggle { text: "闭合"; checked: PlanningController.lineClosed; enabled: !PlanningController.lineFitBusy; onToggled: PlanningController.setLineClosed(checked) }
                        }
                        Text {
                            objectName: "regionLineFitMessage"
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: PlanningController.lineFitMessage
                            color: PlanningController.lineFitValid ? Theme.successGreen : Theme.textSecondary
                            font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                        }
                    }

                    Flow {
                        Layout.fillWidth: true; spacing: Theme.space4 * UiMetrics.uiScale
                        InspectionToggle { text: "ROI 框"; enabled: PerceptionController.parameters.roiEnabled; checked: page.showRoi; onToggled: { page.showRoi=checked; page.updatePreview() } }
                        InspectionToggle { text: "法向"; enabled: PerceptionController.stages[4].state === "SUCCESS"; checked: page.showNormals; onToggled: { page.showNormals=checked; page.updatePreview() } }
                        InspectionToggle { text: "参考区域"; enabled: page.settings.referenceDefined && PerceptionController.stages[3].state === "SUCCESS"; checked: page.showCandidate; onToggled: { page.showCandidate=checked; page.updatePreview() } }
                        InspectionToggle { text: "缺失格"; enabled: page.report.referenceCells>0; checked: page.showMissing; onToggled: { page.showMissing=checked; page.updatePreview() } }
                        ActionButton { text: "+"; implicitWidth: 40 * UiMetrics.uiScale; enabled: CameraController.pointCloudView; onClicked: CameraController.zoomPointCloud(120) }
                        ActionButton { text: "−"; implicitWidth: 40 * UiMetrics.uiScale; enabled: CameraController.pointCloudView; onClicked: CameraController.zoomPointCloud(-120) }
                        Text { text: "点径 "+CameraController.pointCloudPointSize.toFixed(1); color: Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale; height: Theme.heightControl * UiMetrics.uiScale; verticalAlignment: Text.AlignVCenter }
                        Slider { objectName: "regionPointSize"; width: 80 * UiMetrics.uiScale; height: Theme.heightControl * UiMetrics.uiScale; from: 1; to: 6; stepSize: 0.5; value: CameraController.pointCloudPointSize; onMoved: CameraController.pointCloudPointSize=value }
                    }
Flow {
                        Layout.fillWidth: true
                        spacing: Theme.space4 * UiMetrics.uiScale
                        Repeater {
                            model: ["原始", "处理后", "对比"]
                            ActionButton { text: modelData; primary: page.previewMode === ["raw","processed","compare"][index]; implicitWidth: 72 * UiMetrics.uiScale; onClicked: { page.previewMode = ["raw","processed","compare"][index]; page.updatePreview() } }
                        }
                        Repeater {
                            model: ["等轴", "俯视", "正视", "复位"]
                            ActionButton { text: modelData; implicitWidth: 64 * UiMetrics.uiScale; enabled: CameraController.pointCloudView; onClicked: index===3 ? CameraController.resetPointCloudView() : CameraController.setPointCloudView(["iso","top","front"][index]) }
                        }
                    }
                    }
                        }
                    }
ScrollView {
                        id: parameterScroll
                        objectName: "regionParameterScroll"
                        visible: page.rightTab !== 3
                        Layout.fillWidth: true; Layout.fillHeight: true; clip: true
                        contentWidth: availableWidth
                        ColumnLayout {



                            width: parameterScroll.availableWidth
                            spacing: Theme.space8 * UiMetrics.uiScale
                            ColumnLayout {
                                visible: page.rightTab===0
                                Layout.fillWidth: true
                                spacing: Theme.space8 * UiMetrics.uiScale
                                PanelSectionHeader { title: PerceptionController.stages[page.selectedStage].label }
                                Text { Layout.fillWidth: true; wrapMode: Text.Wrap; text: page.selectedStage===0 ? "按体素质心降采样；边长单位 mm。" : page.selectedStage===1 ? "裁剪使用降采样结果，ROI 为来源坐标系中的三维包围盒。" : page.selectedStage===3 ? "已知夹具定位（非自动配准）\nT_workpiece_source = Rz(A)Ry(B)Rx(C) + XYZ" : page.selectedStage===5 ? "仅用于工件坐标系 XY 平面参考区域。面积网格覆盖率不适用于曲面 CAD。" : "计算参数改变会撤销本步骤及后续结果"; color: Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale }
                                Text { objectName: "regionDownsampleStatistics"; visible: page.selectedStage===0; Layout.fillWidth: true; text: "输入 " + page.report.rawCount + " 点 → 降采样 " + (PerceptionController.stages[0].state === "SUCCESS" ? PerceptionController.stages[0].points + " 点" : "待处理"); wrapMode: Text.Wrap; color: Theme.primaryCyan; font.family: UiMetrics.fontFamilyMono; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale }
                                InspectionToggle { visible: page.selectedStage===0; text: "已确认源单位和坐标系"; checked: page.settings.sourceConfirmed; onToggled: PerceptionController.setStageParameters(0,{sourceConfirmed:checked}) }
                                InspectionToggle { visible: page.selectedStage===1; text: "启用 ROI 裁剪"; checked: PerceptionController.parameters.roiEnabled; onToggled: PerceptionController.setParameters({roiEnabled:checked}) }
                                InspectionToggle { visible: page.selectedStage===2; text: "统计离群点去噪"; checked: page.settings.statisticalEnabled; onToggled: PerceptionController.setStageParameters(2,{statisticalEnabled:checked}) }
                                InspectionToggle { visible: page.selectedStage===3; text: "已确认夹具位姿与变换方向"; checked: page.settings.fixtureConfirmed; onToggled: PerceptionController.setStageParameters(3,{fixtureConfirmed:checked}) }
                                InspectionToggle { visible: page.selectedStage===4; text: "法向朝向工件 +Z（取消为 -Z）"; checked: page.settings.normalPositiveZ; onToggled: PerceptionController.setStageParameters(4,{normalPositiveZ:checked}) }
                                InspectionToggle { visible: page.selectedStage===5 && page.settings.ruleType !== "surface_geometry"; text: "已定义平面参考区域"; checked: page.settings.referenceDefined; onToggled: PerceptionController.setStageParameters(5,{referenceDefined:checked}) }
                                RowLayout {
                                    visible: page.selectedStage===5
                                    Layout.fillWidth: true; spacing: Theme.space4 * UiMetrics.uiScale
                                    ActionButton { Layout.fillWidth: true; implicitWidth: 0; text: "配置默认规则"; onClicked: PerceptionController.useDefaultQualityRules() }
                                    ActionButton { Layout.fillWidth: true; implicitWidth: 0; text: "当前配方规则"; enabled: RecipeManager.currentRecipe!==""; onClicked: PerceptionController.loadQualityRecipe(RecipeManager.currentRecipe) }
                                }
                                // 显式选择质量规则集：平面参考与曲面几何互斥，切换不沿用旧规则结论。
                                RowLayout {
                                    visible: page.selectedStage === 5
                                    Layout.fillWidth: true; spacing: Theme.space4 * UiMetrics.uiScale
                                    ActionButton { objectName: "regionRulePlane"; Layout.fillWidth: true; implicitWidth: 0; text: "平面参考规则"; primary: page.settings.ruleType !== "surface_geometry"; onClicked: PerceptionController.setStageParameters(5,{ruleType:"plane_reference"}) }
                                    ActionButton { objectName: "regionRuleSurface"; Layout.fillWidth: true; implicitWidth: 0; text: "曲面几何规则"; primary: page.settings.ruleType === "surface_geometry"; onClicked: PerceptionController.setStageParameters(5,{ruleType:"surface_geometry"}) }
                                }
                                InspectionToggle { objectName: "regionRuleRequireCoverage"; visible: page.selectedStage===5; text: "规则要求参考覆盖（无参考面时阻止放行）"; checked: page.settings.requireCoverage === true; onToggled: PerceptionController.setStageParameters(5,{requireCoverage:checked}) }
                                Text { visible: page.selectedStage===5; Layout.fillWidth: true; wrapMode: Text.Wrap; text: "当前规则：" + (page.settings.ruleType === "surface_geometry" ? "surface_geometry（曲面局部几何；无参考面不计算覆盖率）" : "plane_reference（工件 XY 平面参考网格与平面 RMS）"); color: Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale }
                                Text { visible: page.selectedStage===5; Layout.fillWidth: true; text: "规则来源："+(page.report.recipeName!=="" ? page.report.recipeName : "设备配置 / 会话调整")+(page.report.rulesReady ? "" : " · 缺少有效规则"); wrapMode: Text.Wrap; color: page.report.rulesReady ? Theme.textSecondary : Theme.statusWarning; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale }
                                GridLayout {
                                    Layout.fillWidth: true; columns: 2
                                    rowSpacing: Theme.space8 * UiMetrics.uiScale; columnSpacing: Theme.space8 * UiMetrics.uiScale
                                    Repeater { objectName: "regionStageParamRepeater"; model: page.fields(); InspectionParamField { Layout.fillWidth: true; Layout.minimumWidth: 0; paramKey: modelData.key; label: modelData.label; stage: modelData.stage || 0; preprocessing: modelData.pre || false } }
                                }
                                RowLayout { visible: page.selectedStage===4; Layout.fillWidth: true; Text { text: "箭头显示间隔"; color: Theme.textLabel; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale } SpinBox { from: 1; to: 10000; value: page.normalStride; onValueModified: { page.normalStride=value; page.updatePreview() } } }
                            }
                            Text { visible: page.rightTab===1; Layout.fillWidth: true; text: "区域处理固定先降采样、再裁剪；滤波阶段仅执行其他算子，不重复体素化。"; wrapMode: Text.Wrap; color: Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale }
                            PointCloudProcessingPanel { objectName: "regionProcessingPanel"; stageProcessingMode: true; visible: page.rightTab===1; Layout.fillWidth: true; showToolbar: false }
                            ColumnLayout {
                                objectName: "regionTargetPanel"
                                visible: page.rightTab===2
                                Layout.fillWidth: true
                                spacing: Theme.space8 * UiMetrics.uiScale
                                PanelSectionHeader { title: "打磨目标" }
                                RowLayout {
                                    Layout.fillWidth: true; spacing: Theme.space4 * UiMetrics.uiScale
                                    ActionButton { objectName: "regionCommitFace"; Layout.fillWidth: true; implicitWidth: 0; text: "选面草稿→目标"; enabled: PlanningController.faceComponentCount > 0; onClicked: PlanningController.commitFaceDraftAsTargets() }
                                    ActionButton { objectName: "regionCommitLine"; Layout.fillWidth: true; implicitWidth: 0; text: "线草稿→目标"; enabled: PlanningController.selectionPointCount >= 2; onClicked: PlanningController.commitLineDraftAsTarget() }
                                }
                                RowLayout {
                                    Layout.fillWidth: true; spacing: Theme.space4 * UiMetrics.uiScale
                                    ActionButton { objectName: "regionTargetUndo"; Layout.fillWidth: true; implicitWidth: 0; text: "撤销"; enabled: PlanningController.canUndoTargets; onClicked: PlanningController.undoTargets() }
                                    ActionButton { objectName: "regionTargetRedo"; Layout.fillWidth: true; implicitWidth: 0; text: "重做"; enabled: PlanningController.canRedoTargets; onClicked: PlanningController.redoTargets() }
                                    ActionButton { objectName: "regionTargetClear"; Layout.fillWidth: true; implicitWidth: 0; text: "清空"; enabled: PlanningController.targetCount > 0; onClicked: PlanningController.clearTargets() }
                                }
                                RowLayout {
                                    Layout.fillWidth: true; spacing: Theme.space4 * UiMetrics.uiScale
                                    ActionButton { objectName: "regionTargetValidate"; Layout.fillWidth: true; implicitWidth: 0; text: "校验目标"; enabled: PlanningController.targetCount > 0 && !PlanningController.lineBandBusy && !PlanningController.lineFitBusy; onClicked: PlanningController.validateTargets() }
                                    ActionButton { objectName: "regionTargetConfirm"; Layout.fillWidth: true; implicitWidth: 0; text: PlanningController.targetsConfirmed ? "已确认批次" : "确认目标批次"; primary: PlanningController.targetsConfirmed; enabled: PlanningController.targetCount > 0 && !PlanningController.lineBandBusy && !PlanningController.lineFitBusy; onClicked: PlanningController.confirmTargets() }
                                }
                                RowLayout {
                                    Layout.fillWidth: true; spacing: Theme.space4 * UiMetrics.uiScale
                                    ActionButton { objectName: "regionTargetSave"; Layout.fillWidth: true; implicitWidth: 0; text: "保存目标"; enabled: PlanningController.targetCount > 0; onClicked: targetSaveDialog.open() }
                                    ActionButton { objectName: "regionTargetLoad"; Layout.fillWidth: true; implicitWidth: 0; text: "恢复目标"; onClicked: targetLoadDialog.open() }
                                }
                                Text {
                                    Layout.fillWidth: true; wrapMode: Text.Wrap
                                    visible: PlanningController.targetsConfirmed
                                    text: "已确认批次：" + (PlanningController.confirmedTargetBundle.targetCount || 0) + " 个对象 · "
                                          + (PlanningController.confirmedTargetBundle.createdAt || "") + " · 离线，硬件未验证"
                                    color: Theme.statusNormal
                                    font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                                }
                                Text {
                                    Layout.fillWidth: true; wrapMode: Text.Wrap
                                    text: "目标 " + PlanningController.targetCount + " 个 · 启用且有效目标才可交接"
                                          + (PlanningController.targetsConfirmed ? "" : " · " + PlanningController.targetsIssueSummary)
                                    color: (PlanningController.targetsConfirmed || PlanningController.targetsCanConfirm) ? Theme.textSecondary : Theme.statusWarning
                                    font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                                }
                                ColumnLayout {
                                    objectName: "regionTargetList"
                                    Layout.fillWidth: true
                                    spacing: Theme.space4 * UiMetrics.uiScale
                                    Repeater {
                                        objectName: "regionTargetRepeater"
                                        model: PlanningController.targets
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: Theme.space4 * UiMetrics.uiScale
                                            ActionButton {
                                                objectName: "regionTargetRow" + index
                                                Layout.fillWidth: true; implicitWidth: 0
                                                text: modelData.name + (modelData.state === "STALE" ? " · 待更新" : modelData.state === "INVALID" ? " · 无效" : modelData.state === "CONFIRMED" ? " · 已确认" : "")
                                                primary: PlanningController.selectedTargetId === modelData.id
                                                onClicked: PlanningController.selectTarget(modelData.id)
                                            }
                                            RowLayout {
                                                Layout.fillWidth: true; spacing: Theme.space4 * UiMetrics.uiScale
                                                Text { Layout.fillWidth: true; elide: Text.ElideRight; text: (modelData.kind === "face" ? "面 · " + modelData.pointCount + " 点" : "线 · " + modelData.controlPointCount + " 点") + (modelData.enabled ? "" : " · 已禁用"); color: modelData.enabled ? Theme.textSecondary : Theme.textDisabled; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale }
                                                InspectionToggle { text: "启用"; checked: modelData.enabled; onToggled: PlanningController.setTargetEnabled(modelData.id, checked) }
                                            }
                                        }
                                    }
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    visible: PlanningController.selectedTargetId !== ""
                                    spacing: Theme.space4 * UiMetrics.uiScale
                                    PanelSectionHeader { title: "当前目标" }
                                    TextField {
                                        objectName: "regionTargetName"
                                        Layout.fillWidth: true
                                        text: PlanningController.selectedTarget.name !== undefined ? PlanningController.selectedTarget.name : ""
                                        placeholderText: "目标名称"
                                        selectByMouse: true
                                        onEditingFinished: if (PlanningController.selectedTargetId !== "") PlanningController.renameTarget(PlanningController.selectedTargetId, text)
                                    }
                                    // 线工艺属性：线宽、偏置、道数、所属面、法向侧别、方向与带宽校验。
                                    ColumnLayout {
                                        objectName: "regionTargetLineEditor"
                                        Layout.fillWidth: true
                                        visible: PlanningController.selectedTarget.kind === "line"
                                        spacing: Theme.space4 * UiMetrics.uiScale
                                        PanelSectionHeader { title: "线工艺属性" }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: Theme.space4 * UiMetrics.uiScale
                                            Text { text: "线宽"; color: Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale }
                                            TextField {
                                                objectName: "regionTargetLineWidth"
                                                Layout.fillWidth: true
                                                Layout.minimumWidth: 0
                                                implicitWidth: 72 * UiMetrics.uiScale
                                                Layout.preferredHeight: Theme.heightControl * UiMetrics.uiScale
                                                selectByMouse: true
                                                inputMethodHints: Qt.ImhFormattedNumbersOnly
                                                text: PlanningController.selectedTarget.widthMm !== undefined
                                                      && PlanningController.selectedTarget.widthMm >= 0
                                                      ? Number(PlanningController.selectedTarget.widthMm).toFixed(2) : ""
                                                placeholderText: "必填"
                                                onEditingFinished: {
                                                    var value = parseFloat(text)
                                                    if (!isNaN(value)) PlanningController.setTargetLineWidth(PlanningController.selectedTargetId, value)
                                                }
                                            }
                                            Text { text: "mm"; color: Theme.textUnit; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale }
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            Layout.minimumWidth: 0
                                            wrapMode: Text.Wrap
                                            text: "线宽范围 " + Number(PlanningController.lineWidthMinMm).toFixed(1) + "–"
                                                  + Number(PlanningController.lineWidthMaxMm).toFixed(1) + " mm"
                                                  + (PlanningController.lineWidthRequired ? "（必填，缺失只可保存草稿）" : "")
                                            color: Theme.textDisabled
                                            font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                                        }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: Theme.space4 * UiMetrics.uiScale
                                            Text { text: "偏置"; color: Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale }
                                            TextField {
                                                objectName: "regionTargetLineOffset"
                                                Layout.fillWidth: true
                                                Layout.minimumWidth: 0
                                                implicitWidth: 72 * UiMetrics.uiScale
                                                Layout.preferredHeight: Theme.heightControl * UiMetrics.uiScale
                                                selectByMouse: true
                                                inputMethodHints: Qt.ImhFormattedNumbersOnly
                                                text: PlanningController.selectedTarget.offsetMm !== undefined
                                                      ? Number(PlanningController.selectedTarget.offsetMm).toFixed(2) : "0.00"
                                                onEditingFinished: {
                                                    var value = parseFloat(text)
                                                    if (!isNaN(value)) PlanningController.setTargetLineOffset(PlanningController.selectedTargetId, value)
                                                }
                                            }
                                            Text { text: "道数"; color: Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale }
                                            TextField {
                                                objectName: "regionTargetLinePasses"
                                                Layout.preferredWidth: 56 * UiMetrics.uiScale
                                                Layout.minimumWidth: 40 * UiMetrics.uiScale
                                                Layout.preferredHeight: Theme.heightControl * UiMetrics.uiScale
                                                selectByMouse: true
                                                inputMethodHints: Qt.ImhDigitsOnly
                                                text: PlanningController.selectedTarget.passes !== undefined
                                                      ? PlanningController.selectedTarget.passes : "1"
                                                onEditingFinished: {
                                                    var value = parseInt(text)
                                                    if (!isNaN(value)) PlanningController.setTargetLinePasses(PlanningController.selectedTargetId, value)
                                                }
                                            }
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            text: "所属面：" + (PlanningController.selectedTarget.belongsToFaceName !== undefined
                                                              && PlanningController.selectedTarget.belongsToFaceName !== ""
                                                              ? PlanningController.selectedTarget.belongsToFaceName : "未绑定")
                                            color: Theme.textSecondary
                                            wrapMode: Text.Wrap
                                            font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                                        }
                                        Flow {
                                            Layout.fillWidth: true
                                            spacing: Theme.space4 * UiMetrics.uiScale
                                            Repeater {
                                                model: PlanningController.targets
                                                delegate: ActionButton {
                                                    visible: modelData.kind === "face"
                                                    text: modelData.name
                                                    primary: PlanningController.selectedTarget.belongsToFaceId === modelData.id
                                                    onClicked: PlanningController.setTargetBelongsToFace(
                                                                   PlanningController.selectedTargetId,
                                                                   PlanningController.selectedTarget.belongsToFaceId === modelData.id
                                                                   ? "" : modelData.id)
                                                }
                                            }
                                        }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: Theme.space4 * UiMetrics.uiScale
                                            Text { text: "法向侧别"; color: Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale }
                                            ActionButton {
                                                objectName: "regionTargetNormalPlusZ"
                                                text: "+Z"
                                                implicitWidth: 48 * UiMetrics.uiScale
                                                primary: PlanningController.selectedTarget.normalSideZ > 0
                                                         && Math.abs(PlanningController.selectedTarget.normalSideX) < 0.5
                                                         && Math.abs(PlanningController.selectedTarget.normalSideY) < 0.5
                                                onClicked: PlanningController.setTargetNormalSide(PlanningController.selectedTargetId, 0, 0, 1)
                                            }
                                            ActionButton {
                                                objectName: "regionTargetNormalMinusZ"
                                                text: "-Z"
                                                implicitWidth: 48 * UiMetrics.uiScale
                                                primary: PlanningController.selectedTarget.normalSideZ < 0
                                                         && Math.abs(PlanningController.selectedTarget.normalSideX) < 0.5
                                                         && Math.abs(PlanningController.selectedTarget.normalSideY) < 0.5
                                                onClicked: PlanningController.setTargetNormalSide(PlanningController.selectedTargetId, 0, 0, -1)
                                            }
                                            ActionButton {
                                                objectName: "regionTargetReverse"
                                                Layout.fillWidth: true
                                                implicitWidth: 0
                                                text: PlanningController.selectedTarget.directionReversed === true ? "方向：已反向" : "方向：正向"
                                                primary: PlanningController.selectedTarget.directionReversed === true
                                                onClicked: PlanningController.setTargetDirectionReversed(
                                                               PlanningController.selectedTargetId,
                                                               !(PlanningController.selectedTarget.directionReversed === true))
                                            }
                                        }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: Theme.space4 * UiMetrics.uiScale
                                            ActionButton {
                                                objectName: "regionTargetValidateBand"
                                                Layout.fillWidth: true
                                                implicitWidth: 0
                                                text: PlanningController.lineBandBusy ? "带宽校验中…" : "校验带宽"
                                                enabled: !PlanningController.lineBandBusy
                                                         && PlanningController.selectedTarget.widthMm >= 0
                                                         && PlanningController.selectedTarget.qualityPassed === true
                                                onClicked: PlanningController.validateTargetLineBand(PlanningController.selectedTargetId)
                                            }
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            Layout.minimumWidth: 0
                                            wrapMode: Text.Wrap
                                            visible: PlanningController.selectedTarget.bandMessage !== undefined
                                                     && PlanningController.selectedTarget.bandMessage !== ""
                                            text: PlanningController.selectedTarget.bandMessage !== undefined
                                                  ? PlanningController.selectedTarget.bandMessage : ""
                                            color: PlanningController.selectedTarget.bandPassed === true
                                                   ? Theme.statusNormal : Theme.statusWarning
                                            font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                                        }
                                    }
                                    Text {
                                        Layout.fillWidth: true; wrapMode: Text.Wrap
                                        text: (PlanningController.selectedTarget.kind === "line"
                                                ? "线 · 长度 " + Number(PlanningController.selectedTarget.lengthMm).toFixed(1) + " mm · 采样 " + PlanningController.selectedTarget.samplePointCount + " 点"
                                                : "面 · " + (PlanningController.selectedTarget.areaMm2 >= 0
                                                    ? "面积 " + Number(PlanningController.selectedTarget.areaMm2).toFixed(1) + " mm²（" + PlanningController.selectedTarget.areaMethod + "）"
                                                    : "面积待计算") + " · 边界 " + PlanningController.selectedTarget.boundaryCount + " 格")
                                            + " · " + (PlanningController.selectedTarget.qualityChecked === true
                                                ? (PlanningController.selectedTarget.qualityPassed ? "质量通过" : "质量未通过")
                                                : "未检查")
                                            + " · " + page.targetStateLabel(PlanningController.selectedTarget.state,
                                                                            PlanningController.selectedTarget.issues)
                                        color: (PlanningController.selectedTarget.state === "READY" || PlanningController.selectedTarget.state === "CONFIRMED")
                                            ? Theme.statusNormal : Theme.textSecondary
                                        font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                                    }
                                    Text {
                                        Layout.fillWidth: true; wrapMode: Text.Wrap
                                        visible: PlanningController.selectedTarget.qualityMessage !== undefined && PlanningController.selectedTarget.qualityMessage !== ""
                                        text: PlanningController.selectedTarget.qualityMessage !== undefined ? PlanningController.selectedTarget.qualityMessage : ""
                                        color: Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                                    }
                                    Flow {
                                        Layout.fillWidth: true; spacing: Theme.space4 * UiMetrics.uiScale
                                        ActionButton { objectName: "regionTargetUp"; text: "↑"; implicitWidth: 40 * UiMetrics.uiScale; enabled: PlanningController.targets.length > 1; onClicked: PlanningController.moveTarget(PlanningController.selectedTargetId, -1) }
                                        ActionButton { objectName: "regionTargetDown"; text: "↓"; implicitWidth: 40 * UiMetrics.uiScale; enabled: PlanningController.targets.length > 1; onClicked: PlanningController.moveTarget(PlanningController.selectedTargetId, 1) }
                                        ActionButton { objectName: "regionTargetDuplicate"; text: "复制"; implicitWidth: 56 * UiMetrics.uiScale; onClicked: PlanningController.duplicateTarget(PlanningController.selectedTargetId) }
                                        ActionButton { objectName: "regionTargetDelete"; text: "删除"; implicitWidth: 56 * UiMetrics.uiScale; onClicked: PlanningController.removeTarget(PlanningController.selectedTargetId) }
                                    }
                                }
                                // P2 自动合模线/毛刺线识别：独立搜索范围、类型与有界候选审核。
                                ColumnLayout {
                                    objectName: "regionFeaturePanel"
                                    Layout.fillWidth: true
                                    spacing: Theme.space4 * UiMetrics.uiScale
                                    PanelSectionHeader { title: "自动识别（候选待审核）" }
                                    RowLayout {
                                        Layout.fillWidth: true; spacing: Theme.space4 * UiMetrics.uiScale
                                        ActionButton { objectName: "regionFeatureParting"; Layout.fillWidth: true; implicitWidth: 0; text: "合模线"; primary: PlanningController.featureType === "parting_line"; onClicked: PlanningController.featureType = "parting_line" }
                                        ActionButton { objectName: "regionFeatureBurr"; Layout.fillWidth: true; implicitWidth: 0; text: "毛刺线"; primary: PlanningController.featureType === "burr_line"; onClicked: PlanningController.featureType = "burr_line" }
                                    }
                                    Text { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "搜索范围（来源坐标 mm）仅约束识别，不改写预处理 ROI"; color: Theme.textDisabled; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale }
                                    RowLayout {
                                        Layout.fillWidth: true; spacing: Theme.space4 * UiMetrics.uiScale
                                        TextField { objectName: "regionFeatureMinX"; Layout.fillWidth: true; Layout.minimumWidth: 0; implicitWidth: 48 * UiMetrics.uiScale; placeholderText: "X 下限"; text: page.featureMinX; inputMethodHints: Qt.ImhFormattedNumbersOnly; onEditingFinished: { page.featureMinX = text; page.featureUseSubset = false } }
                                        TextField { objectName: "regionFeatureMinY"; Layout.fillWidth: true; Layout.minimumWidth: 0; implicitWidth: 48 * UiMetrics.uiScale; placeholderText: "Y 下限"; text: page.featureMinY; inputMethodHints: Qt.ImhFormattedNumbersOnly; onEditingFinished: { page.featureMinY = text; page.featureUseSubset = false } }
                                        TextField { objectName: "regionFeatureMinZ"; Layout.fillWidth: true; Layout.minimumWidth: 0; implicitWidth: 48 * UiMetrics.uiScale; placeholderText: "Z 下限"; text: page.featureMinZ; inputMethodHints: Qt.ImhFormattedNumbersOnly; onEditingFinished: { page.featureMinZ = text; page.featureUseSubset = false } }
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true; spacing: Theme.space4 * UiMetrics.uiScale
                                        TextField { objectName: "regionFeatureMaxX"; Layout.fillWidth: true; Layout.minimumWidth: 0; implicitWidth: 48 * UiMetrics.uiScale; placeholderText: "X 上限"; text: page.featureMaxX; inputMethodHints: Qt.ImhFormattedNumbersOnly; onEditingFinished: { page.featureMaxX = text; page.featureUseSubset = false } }
                                        TextField { objectName: "regionFeatureMaxY"; Layout.fillWidth: true; Layout.minimumWidth: 0; implicitWidth: 48 * UiMetrics.uiScale; placeholderText: "Y 上限"; text: page.featureMaxY; inputMethodHints: Qt.ImhFormattedNumbersOnly; onEditingFinished: { page.featureMaxY = text; page.featureUseSubset = false } }
                                        TextField { objectName: "regionFeatureMaxZ"; Layout.fillWidth: true; Layout.minimumWidth: 0; implicitWidth: 48 * UiMetrics.uiScale; placeholderText: "Z 上限"; text: page.featureMaxZ; inputMethodHints: Qt.ImhFormattedNumbersOnly; onEditingFinished: { page.featureMaxZ = text; page.featureUseSubset = false } }
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true; spacing: Theme.space4 * UiMetrics.uiScale
                                        ActionButton {
                                            objectName: "regionFeatureUseFace"
                                            Layout.fillWidth: true; implicitWidth: 0; text: "复用所选面"
                                            enabled: PlanningController.selectedTargetId !== "" && PlanningController.selectedTarget.kind === "face"
                                            onClicked: { if (PlanningController.setFeatureSearchFromFace(PlanningController.selectedTargetId)) page.featureUseSubset = true }
                                        }
                                        ActionButton { objectName: "regionFeatureClearRange"; Layout.fillWidth: true; implicitWidth: 0; text: "清除范围"; onClicked: { PlanningController.clearFeatureSearchRange(); page.featureUseSubset = false } }
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true; spacing: Theme.space4 * UiMetrics.uiScale
                                        BusyIndicator { objectName: "regionFeatureBusy"; visible: running; running: PlanningController.featureBusy; Layout.preferredWidth: 20 * UiMetrics.uiScale; Layout.preferredHeight: 20 * UiMetrics.uiScale }
                                        ActionButton {
                                            objectName: "regionFeatureStart"
                                            Layout.fillWidth: true; implicitWidth: 0; text: PlanningController.featureBusy ? "识别中…" : "开始识别"
                                            enabled: !PlanningController.featureBusy && page.browseTool
                                            onClicked: {
                                                if (!page.featureUseSubset) {
                                                    if (!PlanningController.setFeatureSearchRange(parseFloat(page.featureMinX), parseFloat(page.featureMinY), parseFloat(page.featureMinZ), parseFloat(page.featureMaxX), parseFloat(page.featureMaxY), parseFloat(page.featureMaxZ))) return
                                                }
                                                PlanningController.startFeatureRecognition()
                                            }
                                        }
                                        ActionButton { objectName: "regionFeatureCancel"; Layout.fillWidth: true; implicitWidth: 0; text: "取消识别"; enabled: PlanningController.featureBusy; onClicked: PlanningController.cancelFeatureRecognition() }
                                        ActionButton { objectName: "regionFeatureClear"; Layout.fillWidth: true; implicitWidth: 0; text: "清空候选"; enabled: PlanningController.featureCandidates.length > 0 || PlanningController.featureBusy; onClicked: PlanningController.clearFeatureCandidates() }
                                    }
                                    Text { objectName: "regionFeatureMessage"; Layout.fillWidth: true; Layout.minimumWidth: 0; wrapMode: Text.Wrap; text: PlanningController.featureMessage; color: Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale }
                                    ColumnLayout {
                                        objectName: "regionFeatureCandidateList"
                                        Layout.fillWidth: true
                                        spacing: Theme.space4 * UiMetrics.uiScale
                                        Repeater {
                                            model: PlanningController.featureCandidates
                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: Theme.space4 * UiMetrics.uiScale
                                                Text {
                                                    Layout.fillWidth: true; Layout.minimumWidth: 0; wrapMode: Text.Wrap
                                                    text: modelData.id + " · " + (modelData.featureType === "parting_line" ? "合模线" : "毛刺线")
                                                          + " · 分 " + Number(modelData.score).toFixed(2)
                                                          + " · 长 " + Number(modelData.lengthMm).toFixed(1) + " mm"
                                                          + " · 支持 " + modelData.supportPoints + " 点"
                                                          + " · 证据 " + Number(modelData.evidenceStrength).toFixed(2)
                                                          + (modelData.hasBranch ? " · 分支（需选择）" : "")
                                                          + (modelData.hasGap ? " · 缺口（不架桥）" : "")
                                                          + (modelData.reviewState === "excluded" ? " · 已排除" : modelData.reviewState === "accepted" ? " · 已接受" : "")
                                                    color: modelData.reviewState === "excluded" ? Theme.textDisabled : Theme.textSecondary
                                                    font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                                                }
                                                RowLayout {
                                                    Layout.fillWidth: true; spacing: Theme.space4 * UiMetrics.uiScale
                                                    TextField { id: featureTrimFrom; Layout.preferredWidth: 44 * UiMetrics.uiScale; text: "0"; inputMethodHints: Qt.ImhDigitsOnly; placeholderText: "起" }
                                                    TextField { id: featureTrimTo; Layout.preferredWidth: 44 * UiMetrics.uiScale; text: String(Math.max(0, (modelData.controlPoints ? modelData.controlPoints.length : 1) - 1)); inputMethodHints: Qt.ImhDigitsOnly; placeholderText: "止" }
                                                    ActionButton { objectName: "regionFeatureTrim" + index; text: "截取"; implicitWidth: 0; Layout.fillWidth: true; enabled: modelData.reviewState !== "accepted" && modelData.reviewState !== "excluded"; onClicked: PlanningController.trimFeatureCandidate(modelData.id, parseInt(featureTrimFrom.text), parseInt(featureTrimTo.text)) }
                                                    ActionButton { objectName: "regionFeatureAccept" + index; text: "接受"; implicitWidth: 0; Layout.fillWidth: true; enabled: modelData.reviewState === "pending"; onClicked: PlanningController.acceptFeatureCandidate(modelData.id) }
                                                    ActionButton { objectName: "regionFeatureExclude" + index; text: "排除"; implicitWidth: 0; Layout.fillWidth: true; enabled: modelData.reviewState === "pending"; onClicked: PlanningController.excludeFeatureCandidate(modelData.id) }
                                                }
                                            }
                                        }
                                    }
                                }
                                ColumnLayout {
                                    objectName: "regionPathPanel"
                                    Layout.fillWidth: true
                                    spacing: Theme.space4 * UiMetrics.uiScale
                                    PanelSectionHeader { title: "离线工艺路径（V1.16）" }
                                    RowLayout {
                                        Layout.fillWidth: true; spacing: Theme.space4 * UiMetrics.uiScale
                                        ActionButton { objectName: "regionPathGenerate"; Layout.fillWidth: true; implicitWidth: 0; text: PlanningController.pathPlanBusy ? "路径规划中…" : "生成工艺路径"; primary: true; enabled: PlanningController.planningInputValid && PlanningController.targetsConfirmed && !PlanningController.pathPlanBusy; onClicked: WorkflowController.generateTrajectory() }
                                        ActionButton { objectName: "regionPathCancel"; Layout.fillWidth: true; implicitWidth: 0; text: "取消"; enabled: PlanningController.pathPlanBusy; onClicked: PlanningController.cancelPathPlanning() }
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true; spacing: Theme.space4 * UiMetrics.uiScale
                                        ActionButton { objectName: "regionPathSave"; Layout.fillWidth: true; implicitWidth: 0; text: "保存路径"; enabled: PlanningController.pathPlanAvailable && !PlanningController.pathPlanBusy; onClicked: pathSaveDialog.open() }
                                        ActionButton { objectName: "regionPathLoad"; Layout.fillWidth: true; implicitWidth: 0; text: "恢复预览"; enabled: !PlanningController.pathPlanBusy; onClicked: pathLoadDialog.open() }
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true; spacing: Theme.space4 * UiMetrics.uiScale
                                        ActionButton { objectName: "regionPathOptimize"; Layout.fillWidth: true; implicitWidth: 0; text: "优化目标顺序"; enabled: PlanningController.targetsConfirmed && !PlanningController.pathPlanBusy; onClicked: PlanningController.optimizeTargetOrder() }
                                        ActionButton { objectName: "regionPathApplyOrder"; Layout.fillWidth: true; implicitWidth: 0; text: "采纳顺序"; enabled: PlanningController.targetOrderSuggestion.changed === true && !PlanningController.pathPlanBusy; onClicked: PlanningController.applyTargetOrderSuggestion() }
                                    }
                                    Text {
                                        objectName: "regionPathStatus"
                                        Layout.fillWidth: true; Layout.minimumWidth: 0; wrapMode: Text.Wrap
                                        text: PlanningController.pathPlanStatus !== "" ? PlanningController.pathPlanStatus : "尚无离线路径结果"
                                        color: PlanningController.pathPlanHandoffAllowed ? Theme.statusNormal : (PlanningController.pathPlanMode === "none" ? Theme.textSecondary : Theme.statusWarning)
                                        font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                                    }
                                    Text {
                                        objectName: "regionPathMetrics"
                                        Layout.fillWidth: true; Layout.minimumWidth: 0; wrapMode: Text.Wrap
                                        visible: PlanningController.pathPlanAvailable
                                        text: "道距 " + Number(PlanningController.pathPlanMetrics.nominalSpacingMm).toFixed(1) + " mm"
                                              + " · 接触 " + Number(PlanningController.pathPlanMetrics.contactLengthMm).toFixed(1) + " mm"
                                              + " · 覆盖=" + (PlanningController.pathPlanMetrics.faceCoverageKnown === true
                                                    ? (Number(PlanningController.pathPlanMetrics.faceCoverage) * 100).toFixed(1) + "%"
                                                    : (PlanningController.pathPlanMetrics.lineCoverageKnown === true
                                                        ? (Number(PlanningController.pathPlanMetrics.lineCoverage) * 100).toFixed(1) + "%（弧长）" : "未知"))
                                              + " · 边缘残余 " + (PlanningController.pathPlanMetrics.edgeResidualWidthMm >= 0 ? Number(PlanningController.pathPlanMetrics.edgeResidualWidthMm).toFixed(2) + " mm" : "未知")
                                              + " · 曲面偏差 " + Number(PlanningController.pathPlanMetrics.maxSurfaceDeviationMm).toFixed(2) + " mm"
                                              + " · 工时=" + (PlanningController.pathTimeKnown ? PlanningController.estimatedTimeSec.toFixed(0) + " s" : "未知（离线未定时）")
                                        color: Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                                    }
                                    Text {
                                        objectName: "regionPathIssueSummary"
                                        Layout.fillWidth: true; Layout.minimumWidth: 0; wrapMode: Text.Wrap
                                        visible: PlanningController.pathPlanIssues.length > 0
                                        text: {
                                            var list = PlanningController.pathPlanIssues
                                            var names = []
                                            for (var i = 0; i < Math.min(list.length, 4); ++i) names.push(list[i].code + "：" + list[i].message)
                                            return "问题 " + list.length + " 项 · " + names.join("；") + (list.length > 4 ? " …" : "")
                                        }
                                        color: Theme.statusWarning; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                                    }
                                    Text {
                                        Layout.fillWidth: true; Layout.minimumWidth: 0; wrapMode: Text.Wrap
                                        visible: PlanningController.targetOrderSuggestion.ok === true
                                        text: "顺序建议：" + (PlanningController.targetOrderSuggestion.originalOrder || []).join(" → ")
                                              + " ⇒ " + (PlanningController.targetOrderSuggestion.suggestedOrder || []).join(" → ")
                                              + " · 转场 " + Number(PlanningController.targetOrderSuggestion.originalTransitionMm).toFixed(1)
                                              + " → " + Number(PlanningController.targetOrderSuggestion.suggestedTransitionMm).toFixed(1)
                                              + " mm（节省 " + Number(PlanningController.targetOrderSuggestion.savingMm).toFixed(1) + " mm）"
                                        color: Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                                    }
                                    Text {
                                        Layout.fillWidth: true; Layout.minimumWidth: 0; wrapMode: Text.Wrap
                                        text: "路径仅在工作件局部坐标生成，不含基座姿态、关节可达性、碰撞避障或机器人下发；hardwareValidated=false。"
                                        color: Theme.textDisabled; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                                    }
                                }
                            }

}
                    }
                    InspectionToggle { id: following; objectName: "regionRunFollowing"; text: "继续执行后续步骤"; checked: true }
                    RowLayout {
                        Layout.fillWidth: true; spacing: Theme.space8 * UiMetrics.uiScale
                        ActionButton { objectName: "regionStartStage"; Layout.fillWidth: true; implicitWidth: 0; text: "开始处理"; primary: true; enabled: PerceptionController.inputAvailable && !PerceptionController.busy && !CameraController.busy; onClicked: PerceptionController.startStage(page.selectedStage,following.checked) }
                        ActionButton { objectName: "regionCancelStage"; Layout.fillWidth: true; implicitWidth: 0; text: "取消处理"; enabled: PerceptionController.busy; onClicked: PerceptionController.stopProcessing() }
                    }
                    BusyIndicator { Layout.alignment: Qt.AlignHCenter; implicitWidth: 24 * UiMetrics.uiScale; implicitHeight: 24 * UiMetrics.uiScale; running: PerceptionController.busy; visible: running }
                }
            }
        }
        TechCard {
            objectName: "regionQualityCard"
            Layout.fillWidth: true
            implicitHeight: 88 * UiMetrics.uiScale
            ColumnLayout {
                id: qualityColumn
                anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right; anchors.margins: Theme.space8 * UiMetrics.uiScale
                spacing: Theme.space4 * UiMetrics.uiScale
                GridLayout {
                    Layout.fillWidth: true; columns: 4
                    columnSpacing: Theme.space12 * UiMetrics.uiScale
                    Repeater {
                        model: [{label:"有效点数 / 原始",value:PerceptionController.filteredPointCount+" / "+page.report.rawCount},
                            {label:"平面区域覆盖率",value:page.settings.ruleType === "surface_geometry" ? (page.report.coverageStatus === "required_missing" ? "规则要求参考面" : "无参考面，未计算") : (page.report.referenceCells>0 ? (page.report.coverage*100).toFixed(1)+" %" : "待定义参考面")},
                            {label:"邻域平均点间距",value:PerceptionController.statistics.spacingSamples>0 ? PerceptionController.meanPointSpacing.toFixed(2)+" mm" : "待计算"},
                            {label:"工件定位 / 法向",value:PerceptionController.stages[3].state==="SUCCESS" ? "已知夹具 / "+(page.report.normalRatio*100).toFixed(1)+" %" : "待计算"}]
                        ColumnLayout {
                            Layout.fillWidth: true; Layout.minimumWidth: 0
                            spacing: Theme.space4 * UiMetrics.uiScale
                            Text { Layout.fillWidth: true; text: modelData.label; elide: Text.ElideRight; color: Theme.textLabel; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale }
                            Text { Layout.fillWidth: true; text: modelData.value; elide: Text.ElideRight; color: Theme.textPrimary; font.family: UiMetrics.fontFamilyMono; font.pixelSize: Theme.fontSizeNormal * UiMetrics.uiScale }
                        }
                    }
                }
                Text { Layout.fillWidth: true; text: "离线质量：" + page.stageText(page.report.state) + " · 规则 " + page.settings.ruleType + (page.settings.requireCoverage === true ? "（要求参考覆盖）" : "") + " · " + (page.settings.ruleType === "surface_geometry" ? "无参考面，未计算覆盖率" : "平面 RMS " + (page.report.residualSamples>0 ? page.report.residualMm.toFixed(3)+" mm" : "待计算") + " · 缺失 " + page.report.missingCells + " 格") + " · 耗时 " + page.report.elapsedMs.toFixed(1)+" ms · R"+page.report.revision; color: Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale; elide: Text.ElideRight }
            }
        }
        RowLayout {
            Layout.fillWidth: true; spacing: Theme.space8 * UiMetrics.uiScale
            Text { objectName: "regionStatusMessage"; Layout.fillWidth: true; Layout.maximumHeight: 48 * UiMetrics.uiScale; text: PerceptionController.statusMessage; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; color: page.report.state==="FAILED" ? Theme.statusWarning : Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale }
            ActionButton { visible: !page.parametersOpen; text: "处理"; enabled: !PerceptionController.busy; onClicked: PerceptionController.startStage(page.selectedStage,true) }
            ActionButton { visible: !page.parametersOpen; text: "取消"; enabled: PerceptionController.busy; onClicked: PerceptionController.stopProcessing() }
            ActionButton { objectName: "regionConfirmPlanning"; text: PerceptionController.planningInputValid ? "已确认 · 离线结果" : "确认规划输入"; primary: true; enabled: PerceptionController.canConfirmPlanning && WorkflowController.currentStep===2; onClicked: WorkflowController.confirmRegion() }
            ActionButton { objectName: "regionGenerateTrajectory"; visible: WorkflowController.currentStep>=3; text: "生成演示轨迹"; enabled: PlanningController.planningInputValid && WorkflowController.currentStep===3; onClicked: WorkflowController.generateDemoTrajectory() }
            ActionButton { objectName: "regionEnterSimulation"; visible: WorkflowController.currentStep>=4; text: "进入仿真"; onClicked: WorkflowController.openStep(4) }
        }
    }
}
