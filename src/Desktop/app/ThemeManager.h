#pragma once

#include <QObject>
#include <QString>

namespace equilorien::desktop {

// Applies the Equilorien visual language (light or dark, comfortable or
// compact) to the whole application: palette, font-relative type scale and
// stylesheet. Widgets never hard-code surface colours themselves.
class ThemeManager : public QObject {
    Q_OBJECT
public:
    enum class Theme { Light, Dark, HighContrast };
    enum class Density { Comfortable, Compact };

    // Stable setting names, so persistence and the UI never disagree.
    static QString themeName(Theme theme);          // "light", "dark", "high-contrast"
    static Theme themeFromName(const QString &name); // unknown names fall back to Light

    explicit ThemeManager(QObject *parent = nullptr);

    Theme theme() const;
    Density density() const;

    void setTheme(Theme theme);
    void setDensity(Density density);
    void apply();

signals:
    void themeChanged(equilorien::desktop::ThemeManager::Theme theme);
    void densityChanged(equilorien::desktop::ThemeManager::Density density);

private:
    QString styleSheet() const;

    Theme m_theme = Theme::Light;
    Density m_density = Density::Comfortable;
};

} // namespace equilorien::desktop
