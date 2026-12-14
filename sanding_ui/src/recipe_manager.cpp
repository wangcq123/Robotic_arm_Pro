/**
 * @file recipe_manager.cpp
 * @brief 配方管理 — JSON读写实现
 */
#include "sanding_ui/recipe_manager.h"
#include "sanding_ui/config_loader.h"
#include <QDir>
#include <QDebug>
#include <QFile>
#include <QJsonDocument>
#include <QStandardPaths>

namespace sanding_ui {

RecipeManager::RecipeManager(QObject *parent) : QObject(parent) {
    m_recipeDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/recipes";
    QDir().mkpath(m_recipeDir);
    refreshList();
}

/** @brief 获取配方名称列表 */
QStringList RecipeManager::recipeNames() const { return m_recipeNames; }
/** @brief 获取当前配方名 */
QString RecipeManager::currentRecipe() const { return m_currentRecipe; }

/** @brief 获取配方JSON对象 */
QJsonObject RecipeManager::getRecipe(const QString &name) const {
    if (!sanding_ui::ConfigLoader::isSafeName(name))
        return {};
    QFile file(m_recipeDir + "/" + name + ".json");
    if (!file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024) return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

/** @brief 获取配方字段 */
QStringList RecipeManager::getRecipeFields(const QString &name) const {
    return getRecipe(name).keys();
}

/** @brief 加载配方 */
void RecipeManager::loadRecipe(const QString &name) {
    if (!sanding_ui::ConfigLoader::isSafeName(name)) {
        emit recipeError("INVALID_NAME", sanding_ui::ConfigLoader::safeNameError("配方名"));
        return;
    }
    m_currentRecipe = name;
    emit currentRecipeChanged(); emit recipeLoaded(name);
}

/** @brief 保存工艺配方到 JSON 文件
 *  @param name 配方名称
 *  @param data 配方数据 */
/** @brief 保存配方到JSON */
void RecipeManager::saveRecipe(const QString &name, const QJsonObject &data) {
    if (!sanding_ui::ConfigLoader::isSafeName(name)) {
        emit recipeError("INVALID_NAME", sanding_ui::ConfigLoader::safeNameError("配方名"));
        return;
    }
    QFile file(m_recipeDir + "/" + name + ".json");
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(data).toJson()); file.close();
        if (!m_recipeNames.contains(name)) { m_recipeNames.append(name); emit recipeListChanged(); }
        emit recipeSaved(name);
    }
}

/** @brief 删除配方 */
void RecipeManager::deleteRecipe(const QString &name) {
    if (!sanding_ui::ConfigLoader::isSafeName(name)) {
        emit recipeError("INVALID_NAME", sanding_ui::ConfigLoader::safeNameError("配方名"));
        return;
    }
    QFile::remove(m_recipeDir + "/" + name + ".json");
    m_recipeNames.removeAll(name);
    if (m_currentRecipe == name) m_currentRecipe.clear();
    emit recipeListChanged(); emit currentRecipeChanged(); emit recipeDeleted(name);
}

/** @brief 创建新配方 */
void RecipeManager::newRecipe(const QString &name) {
    if (!sanding_ui::ConfigLoader::isSafeName(name)) {
        emit recipeError("INVALID_NAME", sanding_ui::ConfigLoader::safeNameError("配方名"));
        return;
    }
    loadRecipe(name);
}

/** @brief 刷新配方列表，扫描配方目录中的 JSON 文件 */
void RecipeManager::refreshList() {
    m_recipeNames.clear();
    for (const auto &e : QDir(m_recipeDir).entryList({"*.json"}, QDir::Files))
        m_recipeNames.append(e.chopped(5));
    emit recipeListChanged();
}

} // namespace sanding_ui
