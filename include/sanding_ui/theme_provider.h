#ifndef THEME_PROVIDER_H
#define THEME_PROVIDER_H

/**
 * @file theme_provider.h
 * @brief 视觉主题单例 — 深色配色与字号常量
 */
#include <QObject>
#include <QColor>
#include <QQmlEngine>
#include <QJSEngine>

/**
 * @brief 视觉主题提供者类（QML 单例）
 *
 * 提供深色工业风格的全局视觉配色和尺寸常量，包括：
 * - 背景/面板/分隔线颜色
 * - 主操作色和状态色（正常/警告/故障）
 * - 文字颜色（主/次/禁用）
 * - 各级字号和圆角半径
 */
class ThemeProvider : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QColor bgMain      READ bgMain      CONSTANT)
    Q_PROPERTY(QColor bgPanel1    READ bgPanel1    CONSTANT)
    Q_PROPERTY(QColor bgPanel2    READ bgPanel2    CONSTANT)
    Q_PROPERTY(QColor divider     READ divider     CONSTANT)
    Q_PROPERTY(QColor accent      READ accent      CONSTANT)
    Q_PROPERTY(QColor accentHover READ accentHover CONSTANT)
    Q_PROPERTY(QColor accentPress READ accentPress CONSTANT)
    Q_PROPERTY(QColor accentSoft  READ accentSoft  CONSTANT)
    Q_PROPERTY(QColor accentDeep  READ accentDeep  CONSTANT)
    Q_PROPERTY(QColor glowColor   READ glowColor   CONSTANT)
    Q_PROPERTY(QColor bgGlow      READ bgGlow      CONSTANT)
    Q_PROPERTY(QColor statusNormal  READ statusNormal  CONSTANT)
    Q_PROPERTY(QColor statusWarning READ statusWarning CONSTANT)
    Q_PROPERTY(QColor statusFault   READ statusFault   CONSTANT)
    Q_PROPERTY(QColor statusIdle    READ statusIdle    CONSTANT)
    Q_PROPERTY(QColor textPrimary   READ textPrimary   CONSTANT)
    Q_PROPERTY(QColor textSecondary READ textSecondary CONSTANT)
    Q_PROPERTY(QColor textDisabled  READ textDisabled  CONSTANT)
    Q_PROPERTY(int fontSizePageTitle READ fontSizePageTitle CONSTANT)
    Q_PROPERTY(int fontSizeLargeData READ fontSizeLargeData CONSTANT)
    Q_PROPERTY(int fontSizeCardTitle READ fontSizeCardTitle CONSTANT)
    Q_PROPERTY(int fontSizeNormal    READ fontSizeNormal    CONSTANT)
    Q_PROPERTY(int fontSizeButton    READ fontSizeButton    CONSTANT)
    Q_PROPERTY(int fontSizeSmall     READ fontSizeSmall     CONSTANT)
    Q_PROPERTY(int fontSizeAlarm     READ fontSizeAlarm     CONSTANT)
    Q_PROPERTY(int radiusSmall  READ radiusSmall  CONSTANT)
    Q_PROPERTY(int radiusMedium READ radiusMedium CONSTANT)
    Q_PROPERTY(int radiusLarge  READ radiusLarge  CONSTANT)

public:
    explicit ThemeProvider(QObject *parent = nullptr) : QObject(parent) {}

    QColor bgMain()      const { return QColor("#010A18"); }
    QColor bgPanel1()    const { return QColor("#04101E"); }
    QColor bgPanel2()    const { return QColor("#071A2C"); }
    QColor divider()     const { return QColor("#0E3D63"); }
    QColor accent()      const { return QColor("#00C8FF"); }
    QColor accentHover() const { return QColor("#4ADBFF"); }
    QColor accentPress() const { return QColor("#0090F0"); }
    QColor accentSoft()  const { return QColor("#00E5FF"); }
    QColor accentDeep()  const { return QColor("#0088E8"); }
    QColor glowColor()   const { return QColor("#00C8FF"); }
    QColor bgGlow()      const { return QColor("#062A52"); }
    QColor statusNormal()  const { return QColor("#27E59A"); }
    QColor statusWarning() const { return QColor("#F2B84B"); }
    QColor statusFault()   const { return QColor("#F04444"); }
    QColor statusIdle()    const { return QColor("#6686A8"); }
    QColor textPrimary()   const { return QColor("#F0F6FF"); }
    QColor textSecondary() const { return QColor("#9CB5D2"); }
    QColor textDisabled()  const { return QColor("#536E8C"); }
    int fontSizePageTitle() const { return 24; }
    int fontSizeLargeData() const { return 30; }
    int fontSizeCardTitle() const { return 17; }
    int fontSizeNormal()    const { return 15; }
    int fontSizeButton()    const { return 16; }
    int fontSizeSmall()     const { return 13; }
    int fontSizeAlarm()     const { return 17; }
    int radiusSmall()  const { return 4; }
    int radiusMedium() const { return 6; }
    int radiusLarge()  const { return 8; }

    static QObject *singleton(QQmlEngine *, QJSEngine *) {
        static ThemeProvider instance;
        return &instance;
    }
};

#endif
