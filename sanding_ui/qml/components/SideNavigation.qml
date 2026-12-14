import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

Rectangle {
    id: sideNav
    objectName: "sideNavigation"
    color: Theme.bgCardBottom
    border.color: Theme.borderMuted
    border.width: 1

    property int currentIndex: 0

    readonly property var pages: [
        { name: "首页总览", icon: "⌂" },
        { name: "设备标定", icon: "△" },
        { name: "工件扫描", icon: "▣" },
        { name: "区域规划", icon: "◎" },
        { name: "轨迹仿真", icon: "▷" },
        { name: "打磨执行", icon: "◉" },
        { name: "记录维护", icon: "▤" },
        { name: "系统设置", icon: "⚙" }
    ]

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space8 * UiMetrics.uiScale
        spacing: Theme.space8 * UiMetrics.uiScale

        ListView {
            id: navList
            Layout.fillWidth: true
            Layout.preferredHeight: pages.length * 48 * UiMetrics.uiScale
            model: pages
            spacing: Theme.space4 * UiMetrics.uiScale
            interactive: false

            delegate: ItemDelegate {
                width: navList.width
                height: 44 * UiMetrics.uiScale
                highlighted: index === sideNav.currentIndex
                hoverEnabled: true

                background: Rectangle {
                    radius: Theme.radiusMedium * UiMetrics.uiScale
                    color: highlighted ? Theme.primaryCyanSoft
                           : hovered ? Theme.bgElevated : "transparent"
                    border.color: highlighted ? Theme.primaryCyanBorder : "transparent"
                    border.width: 1

                    Rectangle {
                        visible: highlighted
                        width: 3 * UiMetrics.uiScale
                        height: parent.height - Theme.space16 * UiMetrics.uiScale
                        anchors.left: parent.left
                        anchors.leftMargin: Theme.space4 * UiMetrics.uiScale
                        anchors.verticalCenter: parent.verticalCenter
                        radius: width / 2
                        color: Theme.primaryCyan
                    }
                }

                contentItem: Row {
                    anchors.centerIn: parent
                    spacing: Theme.space12 * UiMetrics.uiScale

                    Text {
                        text: modelData.icon
                        color: highlighted ? Theme.primaryCyan : Theme.textLabel
                        font.pixelSize: 20 * UiMetrics.uiScale
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Text {
                        visible: !rootWindow.narrowMode
                        text: modelData.name
                        color: highlighted ? Theme.textTitle : Theme.textBody
                        font.pixelSize: Theme.fontSizeNormal * UiMetrics.uiScale
                        font.bold: highlighted
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }

                onClicked: sideNav.currentIndex = index
            }
        }

        Item { Layout.fillHeight: true }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 72 * UiMetrics.uiScale
            visible: !rootWindow.narrowMode
            radius: Theme.radiusMedium * UiMetrics.uiScale
            color: Theme.bgCardTop
            border.color: Theme.borderMuted
            border.width: 1

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: Theme.space12 * UiMetrics.uiScale
                spacing: Theme.space4 * UiMetrics.uiScale

                Text {
                    text: "当前运行模式"
                    color: Theme.textLabel
                    font.pixelSize: Theme.fontSizeUnit * UiMetrics.uiScale
                }
                Text {
                    text: "DEMO · 演示模式"
                    color: Theme.warningAmber
                    font.family: UiMetrics.fontFamilyMono
                    font.bold: true
                    font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
                }
                Text {
                    Layout.fillWidth: true
                    text: "真实运动默认禁止"
                    color: Theme.textBody
                    font.pixelSize: Theme.fontSizeUnit * UiMetrics.uiScale
                    elide: Text.ElideRight
                }
            }
        }
    }
}
