#ifndef RECIPE_MANAGER_H
#define RECIPE_MANAGER_H

/**
 * @file recipe_manager.h
 * @brief 配方管理 — 工艺配方JSON增删改查
 */
#include <QObject>
#include <QString>
#include <QStringList>
#include <QJsonObject>
#include <QDateTime>

namespace sanding_ui {

/**
 * @brief 工艺配方管理类
 *
 * 管理打磨工艺配方的增删改查，包括：
 * - JSON 格式配方文件的读写
 * - 配方列表维护
 * - 配方加载和切换
 * - 配方版本标记
 */
class RecipeManager : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QStringList recipeNames READ recipeNames NOTIFY recipeListChanged)
    Q_PROPERTY(QString currentRecipe   READ currentRecipe NOTIFY currentRecipeChanged)

public:
    explicit RecipeManager(QObject *parent = nullptr);

/** @brief 获取配方名称列表 */
    QStringList recipeNames() const;
/** @brief 获取当前配方名 */
    QString currentRecipe() const;

/** @brief 获取配方JSON对象 */
    Q_INVOKABLE QJsonObject getRecipe(const QString &name) const;
/** @brief 获取配方字段 */
    Q_INVOKABLE QStringList getRecipeFields(const QString &name) const;

public slots:
/** @brief 加载配方 */
    void loadRecipe(const QString &name);
/** @brief 保存配方到JSON */
    void saveRecipe(const QString &name, const QJsonObject &data);
/** @brief 删除配方 */
    void deleteRecipe(const QString &name);
/** @brief 创建新配方 */
    void newRecipe(const QString &name);
/** @brief 刷新配方列表 */
    void refreshList();

signals:
    void recipeListChanged();
    void currentRecipeChanged();
    void recipeLoaded(const QString &name);
    void recipeSaved(const QString &name);
    void recipeDeleted(const QString &name);
    void recipeError(const QString &code, const QString &message);

private:
    QStringList m_recipeNames;
    QString     m_currentRecipe;
    QString     m_recipeDir;
};

} // namespace sanding_ui

#endif // RECIPE_MANAGER_H
