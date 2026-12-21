#include "app/AppSettings.h"

namespace equilorien::desktop {

AppSettings::AppSettings()
    : m_settings(QSettings::IniFormat, QSettings::UserScope,
                 QStringLiteral("Equilorien"), QStringLiteral("Equilorien Desktop"))
{
}

QString AppSettings::theme() const
{
    const QString value = m_settings.value(QStringLiteral("appearance/theme"),
                                          QStringLiteral("light")).toString();
    return value == QLatin1String("dark") || value == QLatin1String("high-contrast")
        ? value
        : QStringLiteral("light");
}

void AppSettings::setTheme(const QString &theme)
{
    m_settings.setValue(QStringLiteral("appearance/theme"),
                        theme == QLatin1String("dark") || theme == QLatin1String("high-contrast")
                            ? theme
                            : QStringLiteral("light"));
}

QString AppSettings::density() const
{
    const QString value = m_settings.value(QStringLiteral("appearance/density"),
                                          QStringLiteral("comfortable")).toString();
    return value == QLatin1String("compact") ? value : QStringLiteral("comfortable");
}

void AppSettings::setDensity(const QString &density)
{
    m_settings.setValue(QStringLiteral("appearance/density"),
                        density == QLatin1String("compact") ? density : QStringLiteral("comfortable"));
}

QString AppSettings::language() const
{
    const QString value = m_settings.value(QStringLiteral("appearance/language"),
                                          QStringLiteral("en")).toString();
    if (value == QLatin1String("zh-Hans") || value == QLatin1String("de")) {
        return value;
    }
    return QStringLiteral("en");
}

void AppSettings::setLanguage(const QString &language)
{
    const QString normalized = language == QLatin1String("zh-Hans") || language == QLatin1String("de")
        ? language
        : QStringLiteral("en");
    m_settings.setValue(QStringLiteral("appearance/language"), normalized);
}

bool AppSettings::closeToTray() const
{
    return m_settings.value(QStringLiteral("behavior/closeToTray"), false).toBool();
}

void AppSettings::setCloseToTray(bool enabled)
{
    m_settings.setValue(QStringLiteral("behavior/closeToTray"), enabled);
}

QString AppSettings::databaseLocation() const
{
    return m_settings.value(QStringLiteral("workspace/databaseLocation")).toString();
}

void AppSettings::setDatabaseLocation(const QString &location)
{
    m_settings.setValue(QStringLiteral("workspace/databaseLocation"), location);
}

bool AppSettings::databaseReadOnly() const
{
    return m_settings.value(QStringLiteral("workspace/readOnly"), false).toBool();
}

void AppSettings::setDatabaseReadOnly(bool readOnly)
{
    m_settings.setValue(QStringLiteral("workspace/readOnly"), readOnly);
}

bool AppSettings::firstLaunchCompleted() const
{
    return m_settings.value(QStringLiteral("workspace/firstLaunchCompleted"), false).toBool();
}

void AppSettings::setFirstLaunchCompleted(bool completed)
{
    m_settings.setValue(QStringLiteral("workspace/firstLaunchCompleted"), completed);
}

QString AppSettings::shortcut(const QString &action, const QString &fallback) const
{
    return m_settings
        .value(QStringLiteral("shortcuts/") + action, fallback)
        .toString();
}

void AppSettings::setShortcut(const QString &action, const QString &sequence)
{
    m_settings.setValue(QStringLiteral("shortcuts/") + action, sequence);
}

} // namespace equilorien::desktop
