import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// V1.34 系统联调、目标机性能、分级验收与发布范围审查界面。
Item {
    id: panel

    FilePickerDialog {
        parent: Overlay.overlay
        id: featureDialog
        dialogTitle: "选择合模线/毛刺线验收指标（JSON）"
        nameFilters: ["*.json", "*"]
        selectExisting: true
        startFolder: (typeof AppDataDir === "string") ? AppDataDir : ""
        onFileAccepted: OfflineController.evaluateFeatureLineFile(fileUrl)
    }
    FilePickerDialog {
        parent: Overlay.overlay
        id: perfDialog
        dialogTitle: "选择目标机性能测量数据（JSON）"
        nameFilters: ["*.json", "*"]
        selectExisting: true
        startFolder: (typeof AppDataDir === "string") ? AppDataDir : ""
        onFileAccepted: OfflineController.evaluateTargetPerformanceFile(fileUrl)
    }
    FilePickerDialog {
        parent: Overlay.overlay
        id: stageDialog
        dialogTitle: "选择分级验收证据（JSON）"
        nameFilters: ["*.json", "*"]
        selectExisting: true
        startFolder: (typeof AppDataDir === "string") ? AppDataDir : ""
        onFileAccepted: OfflineController.evaluateStagedAcceptanceFile(fileUrl)
    }
    FilePickerDialog {
        parent: Overlay.overlay
        id: releaseDialog
        dialogTitle: "选择发布范围审查数据（JSON）"
        nameFilters: ["*.json", "*"]
        selectExisting: true
        startFolder: (typeof AppDataDir === "string") ? AppDataDir : ""
        onFileAccepted: OfflineController.reviewReleaseScopeFile(fileUrl)
    }

    ScrollView {
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        ColumnLayout {
            width: parent.width
            spacing: 8 * UiMetrics.uiScale
            PanelSectionHeader { title: "验收矩阵与发布范围（离线评估）" }
            RowLayout {
                spacing: 8 * UiMetrics.uiScale
                TechButton { text: "样本独立性指标"; onClicked: featureDialog.open() }
                TechButton { text: "目标机性能"; onClicked: perfDialog.open() }
                TechButton { text: "分级验收"; onClicked: stageDialog.open() }
                TechButton { text: "发布范围审查"; onClicked: releaseDialog.open() }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Theme.textPrimary
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                text: "状态：" + OfflineController.acceptanceStatus
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                text: JSON.stringify(OfflineController.acceptanceState, null, 2)
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Theme.statusWarning
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                text: "现场只读、非接触、接触与独立计量验收未执行；软件评估不代表现场通过。"
            }
        }
    }
}
