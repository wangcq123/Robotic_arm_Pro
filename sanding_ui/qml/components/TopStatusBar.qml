import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// 顶部全局栏：48px 单行；左 Logo/任务、中标题、右操作员与时间
Rectangle {
    id: topBar
    objectName: "topStatusBar"
    color: Theme.bgCanvas
    border.color: Theme.borderMuted
    border.width: 1

    property date currentTime: new Date()
    implicitHeight: Theme.heightTopBar * UiMetrics.uiScale

    Timer { interval: 1000; running: true; repeat: true; onTriggered: topBar.currentTime = new Date() }

    Rectangle {
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        height: 1
        color: Theme.primaryCyan
        opacity: 0.30
    }

    Row {
        id: leftBlock
        anchors.left: parent.left
        anchors.leftMargin: Theme.space16 * UiMetrics.uiScale
        anchors.verticalCenter: parent.verticalCenter
        spacing: Theme.space12 * UiMetrics.uiScale

        Item {
            id: companyLogoBlock
            height: 28 * UiMetrics.uiScale
            width: height * 2.83
            Rectangle {
                anchors.fill: parent
                radius: Theme.radiusSmall * UiMetrics.uiScale
                color: Theme.textTitle
            }
            Image {
                anchors.fill: parent
                anchors.margins: 4 * UiMetrics.uiScale
                source: "qrc:/images/company_logo.png"
                fillMode: Image.PreserveAspectFit
                smooth: true
                mipmap: true
            }
        }

        Item {
            id: logoBlock
            height: 32 * UiMetrics.uiScale
            width: height * 1.37
            Image {
                anchors.fill: parent
                source: "qrc:/images/robot_arm_logo.png"
                fillMode: Image.PreserveAspectFit
                smooth: true
            }
        }

        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: "任务：" + (TaskManager.taskId || "--") + "    工件：" + (TaskManager.workpieceModel || "--")
            color: Theme.textLabel
            font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
            elide: Text.ElideRight
            width: 280 * UiMetrics.uiScale
        }
    }

    Column {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.verticalCenter: parent.verticalCenter
        spacing: 0
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "机械臂免示教打磨系统"
            color: Theme.textTitle
            font.bold: true
            font.letterSpacing: 4
            font.pixelSize: 18 * UiMetrics.uiScale
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "ROBOT ARM GRINDING SYSTEM"
            color: Theme.textLabel
            font.letterSpacing: 3
            font.pixelSize: Theme.fontSizeUnit * UiMetrics.uiScale
        }
    }

    Text {
        anchors.right: parent.right
        anchors.rightMargin: Theme.space16 * UiMetrics.uiScale
        anchors.verticalCenter: parent.verticalCenter
        text: "操作员  " + (TaskManager.operatorName || "Admin")
              + "    ◷  " + Qt.formatDateTime(topBar.currentTime, "yyyy-MM-dd  HH:mm:ss")
        color: Theme.textLabel
        font.family: UiMetrics.fontFamilyMono
        font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
    }
}
