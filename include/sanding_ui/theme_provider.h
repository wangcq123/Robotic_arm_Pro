#ifndef THEME_PROVIDER_H
#define THEME_PROVIDER_H

/**
 * @file theme_provider.h
 * @brief 视觉主题单例 — 赛博工业暗黑风设计令牌。
 *
 * 颜色、间距与控件高度集中在本类，QML 通过 `Theme` 只读引用。
 * 旧属性保留并映射到新令牌，迁移完成前不得删除。
 */
#include <QColor>
#include <QObject>
#include <QJSEngine>
#include <QQmlEngine>

/**
 * @brief 视觉主题提供者类（QML 单例）
 */
class ThemeProvider : public QObject
{
    Q_OBJECT

    // ── 旧属性（兼容期保留）──────────────────────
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

    // ── 背景层级 ──────────────────────────────────
    Q_PROPERTY(QColor bgCanvas     READ bgCanvas     CONSTANT)
    Q_PROPERTY(QColor bgCardTop    READ bgCardTop    CONSTANT)
    Q_PROPERTY(QColor bgCardBottom READ bgCardBottom CONSTANT)
    Q_PROPERTY(QColor bgElevated   READ bgElevated   CONSTANT)
    Q_PROPERTY(QColor bgSlot       READ bgSlot       CONSTANT)
    Q_PROPERTY(QColor bgHudOverlay READ bgHudOverlay CONSTANT)

    // ── 语义与发光色 ──────────────────────────────
    Q_PROPERTY(QColor primaryBlue    READ primaryBlue    CONSTANT)
    Q_PROPERTY(QColor primaryCyan    READ primaryCyan    CONSTANT)
    Q_PROPERTY(QColor successGreen   READ successGreen   CONSTANT)
    Q_PROPERTY(QColor warningAmber   READ warningAmber   CONSTANT)
    Q_PROPERTY(QColor dangerRed      READ dangerRed      CONSTANT)
    Q_PROPERTY(QColor borderMuted    READ borderMuted    CONSTANT)
    Q_PROPERTY(QColor primaryCyanSoft   READ primaryCyanSoft   CONSTANT)
    Q_PROPERTY(QColor primaryCyanBorder READ primaryCyanBorder CONSTANT)
    Q_PROPERTY(QColor successGreenSoft   READ successGreenSoft   CONSTANT)
    Q_PROPERTY(QColor successGreenBorder READ successGreenBorder CONSTANT)
    Q_PROPERTY(QColor warningAmberSoft   READ warningAmberSoft   CONSTANT)
    Q_PROPERTY(QColor warningAmberBorder READ warningAmberBorder CONSTANT)
    Q_PROPERTY(QColor dangerRedSoft   READ dangerRedSoft   CONSTANT)
    Q_PROPERTY(QColor dangerRedBorder READ dangerRedBorder CONSTANT)

    // ── 文字层级 ──────────────────────────────────
    Q_PROPERTY(QColor textTitle READ textTitle CONSTANT)
    Q_PROPERTY(QColor textBody  READ textBody  CONSTANT)
    Q_PROPERTY(QColor textLabel READ textLabel CONSTANT)
    Q_PROPERTY(QColor textUnit  READ textUnit  CONSTANT)

    // ── 字号层级 ──────────────────────────────────
    Q_PROPERTY(int fontSizeMetric READ fontSizeMetric CONSTANT)
    Q_PROPERTY(int fontSizeUnit   READ fontSizeUnit   CONSTANT)

    // ── 间距模数与控件高度（设计基准像素）────────
    Q_PROPERTY(int space4  READ space4  CONSTANT)
    Q_PROPERTY(int space8  READ space8  CONSTANT)
    Q_PROPERTY(int space12 READ space12 CONSTANT)
    Q_PROPERTY(int space16 READ space16 CONSTANT)
    Q_PROPERTY(int space24 READ space24 CONSTANT)
    Q_PROPERTY(int space32 READ space32 CONSTANT)
    Q_PROPERTY(int heightTopBar        READ heightTopBar        CONSTANT)
    Q_PROPERTY(int heightStatusBar     READ heightStatusBar     CONSTANT)
    Q_PROPERTY(int heightPanelHeader   READ heightPanelHeader   CONSTANT)
    Q_PROPERTY(int heightControl       READ heightControl       CONSTANT)
    Q_PROPERTY(int heightControlPrimary READ heightControlPrimary CONSTANT)

    // ── 三维模型材质（与 UI 令牌分组）────────────
    Q_PROPERTY(QColor modelDiffuse  READ modelDiffuse  CONSTANT)
    Q_PROPERTY(QColor modelAmbient  READ modelAmbient  CONSTANT)
    Q_PROPERTY(QColor modelSpecular READ modelSpecular CONSTANT)
    Q_PROPERTY(int modelShininess   READ modelShininess CONSTANT)

public:
    explicit ThemeProvider(QObject *parent = nullptr) : QObject(parent) {}

    // 旧属性：映射到新令牌
    QColor bgMain()      const { return bgCanvas(); }
    QColor bgPanel1()    const { return bgCardTop(); }
    QColor bgPanel2()    const { return bgSlot(); }
    QColor divider()     const { return borderMuted(); }
    QColor accent()      const { return primaryCyan(); }
    QColor accentHover() const { return QColor("#4ADBFF"); }
    QColor accentPress() const { return QColor("#0090F0"); }
    QColor accentSoft()  const { return primaryCyan(); }
    QColor accentDeep()  const { return primaryBlue(); }
    QColor glowColor()   const { return primaryCyan(); }
    QColor bgGlow()      const { return QColor("#062A52"); }
    QColor statusNormal()  const { return successGreen(); }
    QColor statusWarning() const { return warningAmber(); }
    QColor statusFault()   const { return dangerRed(); }
    QColor statusIdle()    const { return QColor("#6686A8"); }
    QColor textPrimary()   const { return textTitle(); }
    QColor textSecondary() const { return textBody(); }
    QColor textDisabled()  const { return textUnit(); }
    int fontSizePageTitle() const { return 20; }
    int fontSizeLargeData() const { return 22; }
    int fontSizeCardTitle() const { return 15; }
    int fontSizeNormal()    const { return 14; }
    int fontSizeButton()    const { return 14; }
    int fontSizeSmall()     const { return 12; }
    int fontSizeAlarm()     const { return 13; }
    int radiusSmall()  const { return 4; }
    int radiusMedium() const { return 6; }
    int radiusLarge()  const { return 8; }

    // 背景层级
    QColor bgCanvas()     const { return QColor("#070D17"); }
    QColor bgCardTop()    const { return QColor("#0E1A2B"); }
    QColor bgCardBottom() const { return QColor("#0A1422"); }
    QColor bgElevated()   const { return QColor("#162842"); }
    QColor bgSlot()       const { return QColor("#070D17"); }
    QColor bgHudOverlay() const { return QColor(14, 26, 43, 230); } // 90%

    // 语义色
    QColor primaryBlue()  const { return QColor("#00A8FF"); }
    QColor primaryCyan()  const { return QColor("#00E5FF"); }
    QColor successGreen() const { return QColor("#00E676"); }
    QColor warningAmber() const { return QColor("#FFB300"); }
    QColor dangerRed()    const { return QColor("#FF1744"); }
    QColor borderMuted()  const { return QColor("#1E3452"); }
    QColor primaryCyanSoft()   const { return withAlpha(primaryCyan(), 0x26); }
    QColor primaryCyanBorder() const { return withAlpha(primaryCyan(), 0x73); }
    QColor successGreenSoft()   const { return withAlpha(successGreen(), 0x26); }
    QColor successGreenBorder() const { return withAlpha(successGreen(), 0x73); }
    QColor warningAmberSoft()   const { return withAlpha(warningAmber(), 0x26); }
    QColor warningAmberBorder() const { return withAlpha(warningAmber(), 0x73); }
    QColor dangerRedSoft()   const { return withAlpha(dangerRed(), 0x26); }
    QColor dangerRedBorder() const { return withAlpha(dangerRed(), 0x73); }

    // 文字层级
    QColor textTitle() const { return QColor("#F0F6FC"); }
    QColor textBody()  const { return QColor("#C4D9ED"); }
    QColor textLabel() const { return QColor("#8B9EB7"); }
    QColor textUnit()  const { return QColor("#6686A8"); }

    // 字号层级
    int fontSizeMetric() const { return 22; }
    int fontSizeUnit()   const { return 11; }

    // 间距与高度（设计基准）
    int space4()  const { return 4; }
    int space8()  const { return 8; }
    int space12() const { return 12; }
    int space16() const { return 16; }
    int space24() const { return 24; }
    int space32() const { return 32; }
    int heightTopBar()         const { return 56; }
    int heightStatusBar()      const { return 32; }
    int heightPanelHeader()    const { return 36; }
    int heightControl()        const { return 32; }
    int heightControlPrimary() const { return 36; }

    // 三维模型材质
    QColor modelDiffuse()  const { return QColor("#F26A21"); }
    QColor modelAmbient()  const { return QColor("#7B2C08"); }
    QColor modelSpecular() const { return QColor("#FFD0A8"); }
    int modelShininess()   const { return 45; }

    static QObject *singleton(QQmlEngine *, QJSEngine *) {
        static ThemeProvider instance;
        return &instance;
    }

private:
    static QColor withAlpha(const QColor &color, int alpha) {
        return QColor(color.red(), color.green(), color.blue(), alpha);
    }
};

#endif // THEME_PROVIDER_H
