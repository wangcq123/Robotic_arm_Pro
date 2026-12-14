import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// 算子流水线编辑器：目录按钮 + 有序算子卡片（上移/下移/移除 + 参数）
// maxListHeight > 0 时，算子卡片放进固定高度的内部滚动区，避免整页被撑高。
ColumnLayout {
    id: editor
    spacing: Theme.space8 * UiMetrics.uiScale
    property real maxListHeight: 0
    property bool stageProcessingMode: false
    // 区域六步流程已固定降采样/裁剪，仅在此编辑剩余滤波算子；扫描页仍显示完整列表。
    readonly property var visiblePipeline: visibleSteps(PerceptionController.pipeline)
    readonly property var visibleCatalog: stageProcessingMode
        ? PerceptionController.operatorCatalog.filter(function(step) { return step.name !== "voxel" && step.name !== "roi" })
        : PerceptionController.operatorCatalog
    function visibleSteps(steps) {
        if (!stageProcessingMode) return steps
        var result = []
        for (var i = 0; i < steps.length; ++i) {
            if (steps[i].name === "voxel" || steps[i].name === "roi") continue
            result.push({name: steps[i].name, label: steps[i].label, index: result.length, sourceIndex: steps[i].index})
        }
        return result
    }
    function moveStep(step, direction) {
        var delta = direction
        if (stageProcessingMode) delta = visiblePipeline[step.index + direction].sourceIndex - step.sourceIndex
        PerceptionController.moveOperator(step.name, delta)
    }
    readonly property var roiFields: [
        {key: "roiMinX", label: "X 下限 mm"}, {key: "roiMaxX", label: "X 上限 mm"},
        {key: "roiMinY", label: "Y 下限 mm"}, {key: "roiMaxY", label: "Y 上限 mm"},
        {key: "roiMinZ", label: "Z 下限 mm"}, {key: "roiMaxZ", label: "Z 上限 mm"}
    ]
    readonly property var operatorFields: ({
        "roi": roiFields,
        "voxel": [{key: "voxelMm", label: "体素 mm"}],
        "radius": [{key: "radiusMm", label: "去噪半径 mm"}, {key: "minNeighbors", label: "最少邻居"}],
        "cluster": [{key: "clusterRadiusMm", label: "连通半径 mm"}]
    })
    function inPipeline(name) {
        var steps = PerceptionController.pipeline;
        for (var i = 0; i < steps.length; ++i) if (steps[i].name === name) return true;
        return false;
    }

    component OperatorCardBody: ColumnLayout {
        id: body
        property var step: ({})
        spacing: Theme.space8 * UiMetrics.uiScale
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space4 * UiMetrics.uiScale
            Rectangle {
                Layout.alignment: Qt.AlignVCenter
                width: 18 * UiMetrics.uiScale
                height: 18 * UiMetrics.uiScale
                radius: 9 * UiMetrics.uiScale
                color: Theme.primaryCyanBorder
                Text {
                    anchors.centerIn: parent
                    text: body.step.index + 1
                    color: Theme.primaryCyan
                    font.family: UiMetrics.fontFamilyMono
                    font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                }
            }
            Text {
                Layout.fillWidth: true
                text: body.step.label
                elide: Text.ElideRight
                color: Theme.textPrimary
                font.pixelSize: Theme.fontSizeNormal * UiMetrics.uiScale
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space8 * UiMetrics.uiScale
            TechButton {
                objectName: "pointCloudMoveUp_" + body.step.name
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                implicitWidth: 0
                text: "上移"
                enabled: body.step.index > 0
                onClicked: editor.moveStep(body.step, -1)
            }
            TechButton {
                objectName: "pointCloudMoveDown_" + body.step.name
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                implicitWidth: 0
                text: "下移"
                enabled: body.step.index < editor.visiblePipeline.length - 1
                onClicked: editor.moveStep(body.step, 1)
            }
            TechButton {
                objectName: "pointCloudRemoveOp_" + body.step.name
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                implicitWidth: 0
                text: "移除"
                onClicked: PerceptionController.removeOperator(body.step.name)
            }
        }
        Flow {
            Layout.fillWidth: true
            spacing: Theme.space8 * UiMetrics.uiScale
            Repeater {
                model: editor.operatorFields[body.step.name] || []
                delegate: PointCloudParamField {
                    paramKey: modelData.key
                    label: modelData.label
                    fieldWidth: body.step.name === "roi" ? 88 : 112
                }
            }
        }
    }

    component OperatorCard: Rectangle {
        id: card
        property var step: ({})
        Layout.fillWidth: true
        Layout.preferredHeight: cardInner.implicitHeight + 2 * Theme.space8 * UiMetrics.uiScale
        color: Theme.bgSlot
        radius: Theme.radiusSmall * UiMetrics.uiScale
        border.color: Theme.borderMuted
        ColumnLayout {
            id: cardInner
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: Theme.space8 * UiMetrics.uiScale
            spacing: 0
            OperatorCardBody { step: card.step }
        }
    }

    Text {
        Layout.fillWidth: true
        text: "算子目录：点击加入流水线"
        color: Theme.textLabel
        font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
    }
    GridLayout {
        Layout.fillWidth: true
        columns: 2
        columnSpacing: Theme.space8 * UiMetrics.uiScale
        rowSpacing: Theme.space8 * UiMetrics.uiScale
        Repeater {
            model: editor.visibleCatalog
            delegate: TechButton {
                objectName: "pointCloudAddOp_" + modelData.name
                visible: !editor.inPipeline(modelData.name)
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                implicitWidth: 0
                text: "+ " + modelData.label
                onClicked: PerceptionController.addOperator(modelData.name)
            }
        }
    }
    Text {
        Layout.fillWidth: true
        text: "流水线（自上而下执行）"
        color: Theme.textLabel
        font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
    }
    Text {
        Layout.fillWidth: true
        visible: editor.visiblePipeline.length === 0
        text: editor.stageProcessingMode ? "未添加额外滤波算子；可使用步骤参数中的统计去噪" : "流水线为空：仅执行有限值清理与最少区域点门限"
        wrapMode: Text.Wrap
        color: Theme.textSecondary
        font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
    }
    ScrollView {
        id: operatorListScroll
        objectName: "operatorListScroll"
        visible: editor.maxListHeight > 0
        Layout.fillWidth: true
        Layout.preferredHeight: editor.maxListHeight
        clip: true
        contentWidth: availableWidth
        ScrollBar.vertical.policy: ScrollBar.AsNeeded
        ColumnLayout {
            width: operatorListScroll.availableWidth
            spacing: Theme.space8 * UiMetrics.uiScale
            Repeater {
                model: editor.visiblePipeline
                delegate: OperatorCard { step: modelData }
            }
        }
    }
    ColumnLayout {
        Layout.fillWidth: true
        spacing: Theme.space8 * UiMetrics.uiScale
        visible: editor.maxListHeight <= 0
        Repeater {
            model: editor.visiblePipeline
            delegate: OperatorCard { step: modelData }
        }
    }
    Flow {
        Layout.fillWidth: true
        spacing: Theme.space8 * UiMetrics.uiScale
        PointCloudParamField { paramKey: "minRegionPoints"; label: "最少区域点" }
    }
}
