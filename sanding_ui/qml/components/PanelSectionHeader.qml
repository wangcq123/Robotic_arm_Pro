import QtQuick 2.15
import QtQuick.Layouts 1.15

// 面板分区标题：强调短条 + 小号标题，用于侧栏与右侧面板
RowLayout {
    id: sectionHeader
    property string title: ""
    property color accentColor: Theme.primaryCyan
    Layout.fillWidth: true
    spacing: Theme.space8 * UiMetrics.uiScale

    Rectangle {
        Layout.alignment: Qt.AlignVCenter
        width: 3 * UiMetrics.uiScale
        height: 12 * UiMetrics.uiScale
        radius: 1.5 * UiMetrics.uiScale
        color: sectionHeader.accentColor
    }
    Text {
        Layout.fillWidth: true
        text: sectionHeader.title
        elide: Text.ElideRight
        color: Theme.textBody
        font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
        font.bold: true
    }
}
