import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// V1.27 碰撞场景审核、违规区间定位、接触授权差异与绕行对照。
Item {
    id: panel

    FilePickerDialog {
        parent: Overlay.overlay
        id: sceneDialog
        dialogTitle: "选择碰撞场景文件（JSON）"
        nameFilters: ["*.json", "*"]
        selectExisting: true
        startFolder: (typeof AppDataDir === "string") ? AppDataDir : ""
        onFileAccepted: OfflineController.loadCollisionSceneFile(fileUrl)
    }
    FilePickerDialog {
        parent: Overlay.overlay
        id: reviewDialog
        dialogTitle: "选择碰撞复核结果文件（JSON）"
        nameFilters: ["*.json", "*"]
        selectExisting: true
        startFolder: (typeof AppDataDir === "string") ? AppDataDir : ""
        onFileAccepted: OfflineController.loadCollisionReviewFile(fileUrl)
    }

    ScrollView {
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        ColumnLayout {
            width: parent.width
            spacing: 8 * UiMetrics.uiScale
            PanelSectionHeader { title: "场景审核与违规定位" }
            RowLayout {
                spacing: 8 * UiMetrics.uiScale
                TechButton { text: "载入场景"; onClicked: sceneDialog.open() }
                TechButton { text: "载入复核结果"; onClicked: reviewDialog.open() }
                TechButton { text: "核对接触授权"; onClicked: OfflineController.auditCurrentContacts() }
                TechButton { text: "对照绕行"; onClicked: OfflineController.compareCurrentAvoidance() }
                TechButton {
                    text: "采纳绕行"
                    enabled: OfflineController.avoidanceComparison.canAdopt === true
                    onClicked: OfflineController.adoptCurrentAvoidance()
                }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Theme.textPrimary
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                text: "状态：" + OfflineController.collisionStatus
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: OfflineController.collisionSceneAudit.unknownSpace === true ? Theme.statusWarning : Theme.textSecondary
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                text: "场景审核：\n" + JSON.stringify(OfflineController.collisionSceneAudit, null, 2)
            }
            Repeater {
                model: OfflineController.collisionViolations
                delegate: TechButton {
                    Layout.fillWidth: true
                    text: "定位违规 " + index + " · " + modelData.objectA + " / " + modelData.objectB
                          + " · 段 " + modelData.segmentIndex
                    onClicked: OfflineController.selectCollisionViolation(index)
                }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                text: "选中违规/授权差异/绕行对照：\n" + JSON.stringify(OfflineController.collisionSelection, null, 2)
                      + "\n" + JSON.stringify(OfflineController.contactAuthorizationAudit, null, 2)
                      + "\n" + JSON.stringify(OfflineController.avoidanceComparison, null, 2)
            }
        }
    }
}
