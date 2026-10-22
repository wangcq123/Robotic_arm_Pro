import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

Rectangle {
    id: sideNav
    objectName: "sideNavigation"
    color: "#030A14"
    border.color: Theme.divider
    border.width: 1

    property int currentIndex: 0

    readonly property var pages: [
        { name: "首页总览", icon: "⌂" },
        { name: "设备标定", icon: "△" },
        { name: "工件扫描", icon: "▣" },
        { name: "区域规划", icon: "◎" },
        { name: "轨迹仿真", icon: "▷"  },
        { name: "打磨执行", icon: "◉"  },
        { name: "记录维护", icon: "▤" },
        { name: "系统设置", icon: "⚙"  }
    ]

    ListView {
        id: navList
        anchors.fill: parent
        anchors.margins: 6 * UiMetrics.uiScale
        model: pages
        spacing: 0
        interactive: false

        delegate: ItemDelegate {
            width: navList.width
            height: navList.height / pages.length
            highlighted: index === sideNav.currentIndex

            background: Item {
                // 选中项外发光
                Rectangle {
                    visible: highlighted
                    anchors.fill: parent
                    anchors.margins: 6 * UiMetrics.uiScale
                    radius: 12 * UiMetrics.uiScale
                    color: Theme.accent
                    opacity: 0.18
                }

                // 选中项渐变主体（左亮右暗）
                Rectangle {
                    visible: highlighted
                    anchors.fill: parent
                    anchors.margins: 8 * UiMetrics.uiScale
                    radius: 10 * UiMetrics.uiScale
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0.0; color: "#1B7FB4" }
                        GradientStop { position: 0.55; color: "#0D4A73" }
                        GradientStop { position: 1.0; color: "#072A44" }
                    }
                    border.color: "#5500C8FF"
                    border.width: 1
                }

                // 悬浮轻微提亮
                Rectangle {
                    visible: !highlighted && hovered
                    anchors.fill: parent
                    anchors.margins: 8 * UiMetrics.uiScale
                    radius: 10 * UiMetrics.uiScale
                    color: "#0A2A44"
                    opacity: 0.5
                }
            }

            contentItem: Row {
                anchors.centerIn: parent
                spacing: 16 * UiMetrics.uiScale

                Text {
                    text: modelData.icon
                    color: highlighted ? "#7FE6FF" : "#C9E4F8"
                    font.pixelSize: ((24) * UiMetrics.uiScale)
                    style: highlighted ? Text.Sunken : Text.Normal
                    styleColor: highlighted ? "#9900C8FF" : "#00000000"
                    anchors.verticalCenter: parent.verticalCenter
                }
                Text {
                    visible: !rootWindow.narrowMode
                    text: modelData.name
                    color: highlighted ? "#8FE9FF" : "#E6F1FA"
                    font.pixelSize: ((16) * UiMetrics.uiScale)
                    font.bold: highlighted
                    anchors.verticalCenter: parent.verticalCenter
                }
            }

            onClicked: sideNav.currentIndex = index
        }
    }
}
