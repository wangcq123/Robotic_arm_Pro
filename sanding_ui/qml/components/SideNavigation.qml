import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

Rectangle {
    id: sideNav
    objectName: "sideNavigation"
    color: Theme.bgCanvas
    border.color: Theme.borderMuted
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
        anchors.margins: Theme.space8 * UiMetrics.uiScale
        model: pages
        spacing: 0
        interactive: false

        delegate: ItemDelegate {
            width: navList.width
            height: navList.height / pages.length
            highlighted: index === sideNav.currentIndex

            background: Item {
                // 选中项渐变主体（左亮右暗）
                Rectangle {
                    visible: highlighted
                    anchors.fill: parent
                    anchors.margins: Theme.space8 * UiMetrics.uiScale
                    radius: Theme.radiusMedium * UiMetrics.uiScale
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0.0; color: Theme.primaryCyan }
                        GradientStop { position: 0.55; color: Theme.primaryCyanBorder }
                        GradientStop { position: 1.0; color: Theme.bgCardBottom }
                    }
                    border.color: Theme.primaryCyanSoft
                    border.width: 1
                }

                // 悬浮轻微提亮
                Rectangle {
                    visible: !highlighted && hovered
                    anchors.fill: parent
                    anchors.margins: Theme.space8 * UiMetrics.uiScale
                    radius: Theme.radiusMedium * UiMetrics.uiScale
                    color: Theme.bgCardTop
                    opacity: 0.5
                }
            }

            contentItem: Row {
                anchors.centerIn: parent
                spacing: 16 * UiMetrics.uiScale

                Text {
                    text: modelData.icon
                    color: highlighted ? Theme.primaryCyan : Theme.textBody
                    font.pixelSize: 20 * UiMetrics.uiScale
                    style: highlighted ? Text.Sunken : Text.Normal
                    styleColor: highlighted ? Theme.primaryCyanBorder : "transparent"
                    anchors.verticalCenter: parent.verticalCenter
                }
                Text {
                    visible: !rootWindow.narrowMode
                    text: modelData.name
                    color: highlighted ? Theme.primaryCyan : Theme.textTitle
                    font.pixelSize: Theme.fontSizeNormal * UiMetrics.uiScale
                    font.bold: highlighted
                    anchors.verticalCenter: parent.verticalCenter
                }
            }

            onClicked: sideNav.currentIndex = index
        }
    }
}
