import QtQuick 2.15

// 赛博工业面板：单层渐变主体 + 1px 边框 + 顶部装饰线（不再使用光晕实线框）
Rectangle {
    id: techCard
    color: "transparent"
    radius: ((Theme.radiusMedium) * UiMetrics.uiScale)

    property color cardColorTop: Theme.bgCardTop
    property color cardColorBottom: Theme.bgCardBottom
    property color borderColor: Theme.borderMuted
    property color accentColor: Theme.primaryCyan
    property bool glowEnabled: true
    property bool topHighlight: true
    property bool cornerMark: false

    implicitHeight: 120 * UiMetrics.uiScale

    // 单层主体：渐变填充 + 1px 边框
    Rectangle {
        anchors.fill: parent
        radius: techCard.radius
        gradient: Gradient {
            GradientStop { position: 0.0; color: techCard.cardColorTop }
            GradientStop { position: 1.0; color: techCard.cardColorBottom }
        }
        border.color: techCard.borderColor
        border.width: 1
    }

    // 顶部装饰线（非边框，不计入实线层数）
    Rectangle {
        visible: techCard.topHighlight
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.leftMargin: techCard.radius + Theme.space8 * UiMetrics.uiScale
        anchors.rightMargin: techCard.radius + Theme.space8 * UiMetrics.uiScale
        height: 1
        color: techCard.accentColor
        opacity: techCard.glowEnabled ? 0.45 : 0
    }

    // 左上角强调竖条（装饰，不是嵌套框）
    Rectangle {
        visible: techCard.cornerMark
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.leftMargin: Theme.space12 * UiMetrics.uiScale
        anchors.topMargin: Theme.space12 * UiMetrics.uiScale
        width: 3 * UiMetrics.uiScale
        height: 14 * UiMetrics.uiScale
        radius: 1.5 * UiMetrics.uiScale
        color: techCard.accentColor
    }
}
