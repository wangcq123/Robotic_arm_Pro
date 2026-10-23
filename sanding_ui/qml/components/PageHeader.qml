import QtQuick 2.15
import QtQuick.Layouts 1.15

// 页面标题：发光指示块 + 发光标题 + 英文副标 + 渐变分隔线
ColumnLayout {
    id: pageHeader
    objectName: "pageHeader"
    spacing: Theme.space4 * UiMetrics.uiScale
    implicitHeight: Theme.heightPanelHeader * UiMetrics.uiScale
    Layout.preferredHeight: Theme.heightPanelHeader * UiMetrics.uiScale

    property string title: ""
    property string subtitle: ""

    RowLayout {
        spacing: Theme.space8 * UiMetrics.uiScale

        // 发光指示块
        Rectangle {
            width: 3 * UiMetrics.uiScale
            height: 14 * UiMetrics.uiScale
            radius: 1.5 * UiMetrics.uiScale
            Layout.alignment: Qt.AlignVCenter
            gradient: Gradient {
                GradientStop { position: 0.0; color: Theme.accentSoft }
                GradientStop { position: 1.0; color: Theme.accentDeep }
            }
            // 指示块光晕
            Rectangle {
                anchors.fill: parent
                radius: parent.radius
                color: Theme.accent
                opacity: 0.4
            }
        }

        Text {
            text: pageHeader.title
            color: Theme.textPrimary
            font.pixelSize: ((Theme.fontSizePageTitle) * UiMetrics.uiScale)
            font.bold: true
            style: Text.Sunken
            styleColor: Theme.primaryCyanBorder
            Layout.alignment: Qt.AlignVCenter
        }

        Text {
            visible: pageHeader.subtitle !== ""
            text: pageHeader.subtitle
            color: Theme.textLabel
            font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
            font.letterSpacing: 2
            Layout.alignment: Qt.AlignBottom
        }

        Item { Layout.fillWidth: true }
    }

    // 渐变分隔线
    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 1
        gradient: Gradient {
            GradientStop { position: 0.0; color: Theme.accent }
            GradientStop { position: 0.6; color: Theme.primaryCyanSoft }
            GradientStop { position: 1.0; color: "transparent" }
        }
    }
}
