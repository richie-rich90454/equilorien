#pragma once

#include <QSettings>
#include <QString>

namespace equilorien::desktop {

// Small typed wrapper around QSettings. Only presentation preferences live
// here; planning data belongs to the workspace database.
class AppSettings {
public:
    AppSettings();

    QString theme() const;              // "light" (default) or "dark"
    void setTheme(const QString &theme);

    QString density() const;            // "comfortable" (default) or "compact"
    void setDensity(const QString &density);

    QString language() const;           // "en" (default), "zh-Hans", "de"
    void setLanguage(const QString &language);

    bool closeToTray() const;            // false by default
    void setCloseToTray(bool enabled);

    QString databaseLocation() const;   // empty when never chosen
    void setDatabaseLocation(const QString &location);

private:
    QSettings m_settings;
};

} // namespace equilorien::desktop
