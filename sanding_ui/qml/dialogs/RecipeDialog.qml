import QtQuick 2.12
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.12
import "../components"

Dialog {
    id: recipeDialog
    modal: true
    title: "工艺配方"

    x: (parent.width - width) / 2
    y: (parent.height - height) / 2
    width: 400 * UiMetrics.uiScale

    background: Rectangle {
        color: "transparent"
        radius: UiMetrics.scaled(Theme.radiusMedium) + 2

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
            anchors.margins: 2
            radius: UiMetrics.scaled(Theme.radiusMedium)
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#0A2844" }
                GradientStop { position: 1.0; color: "#041024" }
            }
            border.color: Theme.divider
            border.width: 1
        }
    }

    header: Text {
        text: recipeDialog.title
        color: Theme.textPrimary
        font.pixelSize: UiMetrics.scaled(Theme.fontSizeCardTitle)
        font.bold: true
        padding: 16 * UiMetrics.uiScale
        style: Text.Sunken
        styleColor: "#4D00C8FF"
    }

    contentItem: ColumnLayout {
        spacing: 8 * UiMetrics.uiScale
        width: parent.width

        ListView {
            Layout.fillWidth: true; Layout.preferredHeight: 200 * UiMetrics.uiScale
            model: RecipeManager.recipeNames
            delegate: ItemDelegate {
                width: parent.width; height: 36 * UiMetrics.uiScale
                Text { anchors.centerIn: parent; text: modelData; color: Theme.textPrimary; font.pixelSize: UiMetrics.scaled(Theme.fontSizeNormal) }
                onClicked: RecipeManager.loadRecipe(modelData)
            }
        }
        RowLayout {
            TechButton { text: "新建"; onClicked: RecipeManager.newRecipe("新配方") }
            TechButton { text: "保存"; onClicked: RecipeManager.saveRecipe(RecipeManager.currentRecipe, {}) }
            TechButton { text: "关闭"; buttonColor: "#2E6DA4"; buttonColor2: "#1B4A78"; onClicked: recipeDialog.close() }
        }
    }
}
