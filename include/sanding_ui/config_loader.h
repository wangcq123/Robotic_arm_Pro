#ifndef CONFIG_LOADER_H
#define CONFIG_LOADER_H

/**
 * @file config_loader.h
 * @brief 统一配置加载入口：文件查找、YAML 只读文档、优先级解析与名称校验。
 *
 * 优先级固定为 环境变量 > QSettings > YAML > 代码内置安全默认。
 * 配置缺失使用安全默认；显式提供但非法的值被拒绝并记录可定位提示，
 * 不会静默采用越界值。本模块不持有全局状态，便于测试隔离。
 */
#include <QByteArray>
#include <QString>
#include <memory>

class QSettings;

namespace sanding_ui
{

/**
 * @brief 只读 YAML 配置文档，对上层隐藏 yaml-cpp 类型。
 *
 * 使用点分路径访问嵌套字段，例如 "camera.rvc.exposure_us"。
 * 数值读取带范围校验；非法值返回调用方给定的安全默认。
 */
class ConfigDocument
{
public:
    ConfigDocument();
    ~ConfigDocument();

    /** @brief 从文件加载；失败时 error 给出可定位原因 */
    bool loadFile(const QString &path, QString *error = nullptr);
    /** @brief 从内存 YAML 数据加载 */
    bool loadData(const QByteArray &data, QString *error = nullptr);
    bool isLoaded() const;

    bool contains(const QString &dottedKey) const;
    QString stringValue(const QString &dottedKey, const QString &fallback) const;
    /** @brief 读取整数；valid=false 表示字段存在但非法（缺失不算非法） */
    int intValue(const QString &dottedKey, int fallback, int minValue, int maxValue,
                 bool *valid = nullptr) const;
    /** @brief 读取有限浮点数；valid=false 表示字段存在但非法 */
    double doubleValue(const QString &dottedKey, double fallback, double minValue,
                       double maxValue, bool *valid = nullptr) const;
    bool boolValue(const QString &dottedKey, bool fallback) const;

    /** @brief 序列长度；非序列返回 0 */
    int sequenceSize(const QString &dottedKey) const;
    /** @brief 取序列元素；越界返回未加载文档 */
    ConfigDocument sequenceItem(const QString &dottedKey, int index) const;

private:
    struct Impl;
    std::shared_ptr<Impl> m_impl;
};

/**
 * @brief 配置查找与优先级解析工具（无状态静态接口）。
 */
class ConfigLoader
{
public:
    /** @brief 按运行目录与工作目录查找配置文件名；未找到返回空 */
    static QString findConfigFile(const QString &fileName);
    /** @brief 查找并加载配置文件 */
    static ConfigDocument load(const QString &fileName, QString *error = nullptr,
                               QString *resolvedPath = nullptr);

    // 优先级：env > QSettings > YAML > fallback。source 返回实际来源，便于诊断。
    static QString resolveString(const QString &envName, const QSettings &settings,
                                 const QString &settingsKey, const ConfigDocument &document,
                                 const QString &yamlKey, const QString &fallback,
                                 QString *source = nullptr);
    /** @brief 可选字符串：YAML/QSettings 中显式空值合法，不记录“为空”提示 */
    static QString resolveOptionalString(const QString &envName, const QSettings &settings,
                                         const QString &settingsKey,
                                         const ConfigDocument &document,
                                         const QString &yamlKey,
                                         QString *source = nullptr);
    static int resolveInt(const QString &envName, const QSettings &settings,
                          const QString &settingsKey, const ConfigDocument &document,
                          const QString &yamlKey, int fallback, int minValue, int maxValue,
                          QString *source = nullptr);
    static double resolveDouble(const QString &envName, const QSettings &settings,
                                const QString &settingsKey, const ConfigDocument &document,
                                const QString &yamlKey, double fallback, double minValue,
                                double maxValue, QString *source = nullptr);
    static bool resolveBool(const QString &envName, const QSettings &settings,
                            const QString &settingsKey, const ConfigDocument &document,
                            const QString &yamlKey, bool fallback,
                            QString *source = nullptr);

    /** @brief 路径组件白名单：字母、数字、下划线与连字符，长度 1..maxLength */
    static bool isSafeName(const QString &name, int maxLength = 64);
    /** @brief 白名单校验失败时的统一错误说明 */
    static QString safeNameError(const QString &label);
};

} // namespace sanding_ui

#endif // CONFIG_LOADER_H
