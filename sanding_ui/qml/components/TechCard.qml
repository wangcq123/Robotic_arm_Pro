import QtQuick 2.15

// 科技感面板容器：渐变填充 + 霓虹发光边框 + 顶部高光线 + 角标
// 子元素直接声明在 TechCard 内部，会显示在面板之上
Rectangle {
    id: techCard
    color: "transparent"
    radius: ((Theme.radiusMedium) * UiMetrics.uiScale)

    property color cardColorTop: "#0A2440"
    property color cardColorBottom: "#051428"
    property color borderColor: Theme.accent
    property bool glowEnabled: true
    property bool topHighlight: true
    property bool cornerMark: false
    property real glowOpacity: 0.22

    // 外层霓虹光晕边框
    Rectangle {
        anchors.fill: parent
        radius: techCard.radius + 2 * UiMetrics.uiScale
        color: "transparent"
        border.color: techCard.borderColor
        border.width: 3 * UiMetrics.uiScale
        opacity: techCard.glowEnabled ? techCard.glowOpacity : 0
    }

    // 主体渐变面板
    Rectangle {
        anchors.fill: parent
        radius: techCard.radius
        gradient: Gradient {
            GradientStop { position: 0.0; color: techCard.cardColorTop }
            GradientStop { position: 1.0; color: techCard.cardColorBottom }
        }
        border.color: techCard.glowEnabled ? techCard.borderColor : Theme.divider
        border.width: 1
    }

    // 顶部高光线
    Rectangle {
        visible: techCard.topHighlight
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.leftMargin: techCard.radius + 4
        anchors.rightMargin: techCard.radius + 4
        height: 1
        color: techCard.borderColor
        opacity: 0.45
    }

    // 左上角发光角标
    Rectangle {
        visible: techCard.cornerMark
        anchors.left: parent.left
        anchors.top: parent.top
        width: 14 * UiMetrics.uiScale
        height: 14 * UiMetrics.uiScale
        color: "transparent"
        border.color: techCard.borderColor
        border.width: 1
        opacity: 0.9

        Rectangle {
            anchors.fill: parent
            anchors.margins: 3 * UiMetrics.uiScale
            color: techCard.borderColor
            opacity: 0.5
        }
    }
}
