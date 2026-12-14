import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

Rectangle {
    id: topBar
    objectName: "topStatusBar"
    color: Theme.bgCardBottom
    border.color: Theme.borderMuted
    border.width: 1

    property date currentTime: new Date()
    implicitHeight: Theme.heightTopBar * UiMetrics.uiScale

    Timer {
        interval: 1000
        running: true
        repeat: true
        onTriggered: topBar.currentTime = new Date()
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 1
        color: Theme.primaryBlue
        opacity: 0.45
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.space16 * UiMetrics.uiScale
        anchors.rightMargin: Theme.space16 * UiMetrics.uiScale
        spacing: Theme.space16 * UiMetrics.uiScale

        RowLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: Theme.space12 * UiMetrics.uiScale

            Item {
                Layout.preferredWidth: 72 * UiMetrics.uiScale
                Layout.preferredHeight: 28 * UiMetrics.uiScale
                Layout.alignment: Qt.AlignVCenter

                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radiusSmall * UiMetrics.uiScale
                    color: Theme.textTitle
                }
                Image {
                    anchors.fill: parent
                    anchors.margins: Theme.space4 * UiMetrics.uiScale
                    source: "qrc:/images/company_logo.png"
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                    mipmap: true
                }
            }

            Rectangle {
                Layout.preferredWidth: 1
                Layout.preferredHeight: 24 * UiMetrics.uiScale
                color: Theme.borderMuted
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 0

                Text {
                    Layout.fillWidth: true
                    text: "当前任务  " + (TaskManager.taskId || "--")
                    color: Theme.primaryCyan
                    font.family: UiMetrics.fontFamilyMono
                    font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                    elide: Text.ElideRight
                }
                Text {
                    Layout.fillWidth: true
                    visible: !rootWindow.narrowMode
                    text: "工件类型  " + (TaskManager.workpieceModel || "--")
                    color: Theme.textLabel
                    font.pixelSize: Theme.fontSizeUnit * UiMetrics.uiScale
                    elide: Text.ElideRight
                }
            }
        }

        ColumnLayout {
            spacing: 0
            Layout.alignment: Qt.AlignVCenter

            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                spacing: Theme.space8 * UiMetrics.uiScale

                Text {
                    text: "机械臂免示教打磨系统"
                    color: Theme.textTitle
                    font.bold: true
                    font.letterSpacing: rootWindow.narrowMode ? 1 : 3
                    font.pixelSize: (rootWindow.narrowMode ? 16 : 18) * UiMetrics.uiScale
                }
                Text {
                    visible: !rootWindow.narrowMode
                    text: "HMI V1.13"
                    color: Theme.primaryCyan
                    font.family: UiMetrics.fontFamilyMono
                    font.pixelSize: Theme.fontSizeUnit * UiMetrics.uiScale
                }
            }
            Text {
                Layout.alignment: Qt.AlignHCenter
                visible: !rootWindow.narrowMode
                text: "3D VISION & FORCE CONTROL GRINDING SYSTEM"
                color: Theme.textLabel
                font.letterSpacing: 2
                font.pixelSize: Theme.fontSizeUnit * UiMetrics.uiScale
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
            spacing: 0

            Text {
                Layout.alignment: Qt.AlignRight
                text: "操作员  " + (TaskManager.operatorName || "Admin")
                color: Theme.textBody
                font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
            }
            Text {
                Layout.alignment: Qt.AlignRight
                text: Qt.formatDateTime(topBar.currentTime, "yyyy-MM-dd  HH:mm:ss")
                color: Theme.textLabel
                font.family: UiMetrics.fontFamilyMono
                font.pixelSize: Theme.fontSizeUnit * UiMetrics.uiScale
            }
        }
    }
}
