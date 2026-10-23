import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import "../components"

Dialog {
    id: numpad
    modal: true
    width: 240 * UiMetrics.uiScale

    property string value: ""

    signal accepted(string result)

    x: (parent.width - width) / 2
    y: (parent.height - height) / 2

    background: Rectangle {
        color: "transparent"
        radius: ((Theme.radiusMedium) * UiMetrics.uiScale) + 2

        // 霓虹光晕边框
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: "transparent"
            border.color: Theme.accent
            border.width: 3 * UiMetrics.uiScale
            opacity: 0.28
        }
        // 渐变主体
        Rectangle {
            anchors.fill: parent
            anchors.margins: 4
            radius: ((Theme.radiusMedium) * UiMetrics.uiScale)
            gradient: Gradient {
                GradientStop { position: 0.0; color: Theme.bgCardTop }
                GradientStop { position: 1.0; color: Theme.bgCardBottom }
            }
            border.color: Theme.divider
            border.width: 1
        }
    }

    contentItem: ColumnLayout {
        spacing: 4 * UiMetrics.uiScale

        TextField {
            id: display
            Layout.fillWidth: true
            text: numpad.value
            color: Theme.textPrimary; font.pixelSize: ((Theme.fontSizeLargeData) * UiMetrics.uiScale)
            horizontalAlignment: Text.AlignRight
            readOnly: true
            background: Rectangle {
                color: Theme.bgPanel2; radius: 4
                border.color: Theme.accent
                border.width: 1
            }
        }

        GridLayout {
            columns: 3; Layout.fillWidth: true
            Repeater {
                model: ["1","2","3","4","5","6","7","8","9",".","0","⌫"]
                TechButton {
                    Layout.preferredWidth: 56 * UiMetrics.uiScale; Layout.preferredHeight: 48 * UiMetrics.uiScale
                    text: modelData
                    buttonColor: modelData === "⌫" ? Theme.primaryCyan : Theme.accent
                    buttonColor2: modelData === "⌫" ? Theme.accentDeep : Theme.accentDeep
                    onClicked: {
                        if (text === "⌫") numpad.value = numpad.value.slice(0, -1)
                        else numpad.value += text
                    }
                }
            }
        }

        RowLayout {
            TechButton {
                text: "确定"; Layout.fillWidth: true
                onClicked: { accepted(numpad.value); numpad.close() }
            }
            TechButton {
                text: "取消"; Layout.fillWidth: true
                buttonColor: Theme.primaryCyan; buttonColor2: Theme.accentDeep
                onClicked: numpad.close()
            }
        }
    }
}
