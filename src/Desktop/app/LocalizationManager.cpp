#include "app/LocalizationManager.h"

#include <QCoreApplication>
#include <QLibraryInfo>
#include <QTranslator>

namespace equilorien::desktop {

LocalizationManager::LocalizationManager(QObject *parent)
    : QObject(parent)
{
}

QStringList LocalizationManager::supportedLanguages()
{
    return {QStringLiteral("en"), QStringLiteral("zh-Hans"), QStringLiteral("de")};
}

QString LocalizationManager::displayName(const QString &code)
{
    if (code == QLatin1String("zh-Hans")) {
        return QStringLiteral("\u7B80\u4F53\u4E2D\u6587");
    }
    if (code == QLatin1String("de")) {
        return QStringLiteral("Deutsch");
    }
    return QStringLiteral("English");
}

QString LocalizationManager::currentLanguage() const
{
    return m_current;
}

bool LocalizationManager::apply(const QString &code)
{
    if (qApp == nullptr) {
        return false;
    }

    if (m_appInstalled) {
        qApp->removeTranslator(&m_appTranslator);
        m_appInstalled = false;
    }
    if (m_qtInstalled) {
        qApp->removeTranslator(&m_qtTranslator);
        m_qtInstalled = false;
    }

    const QString normalized = supportedLanguages().contains(code) ? code : QStringLiteral("en");
    m_current = normalized;

    bool loaded = normalized == QLatin1String("en"); // English is the source language.
    if (normalized != QLatin1String("en")) {
        const QString locale = normalized == QLatin1String("zh-Hans")
            ? QStringLiteral("zh_CN")
            : normalized;

        const QStringList candidates = {
            QCoreApplication::applicationDirPath() + QStringLiteral("/translations/equilorien_%1.qm").arg(locale),
            QStringLiteral(":/i18n/equilorien_%1.qm").arg(locale)
        };
        for (const QString &candidate : candidates) {
            if (m_appTranslator.load(candidate)) {
                m_appInstalled = qApp->installTranslator(&m_appTranslator);
                loaded = loaded || m_appInstalled;
                break;
            }
        }

        const QString qtCatalog = QLibraryInfo::path(QLibraryInfo::TranslationsPath)
            + QStringLiteral("/qtbase_%1.qm").arg(locale);
        if (m_qtTranslator.load(qtCatalog)) {
            m_qtInstalled = qApp->installTranslator(&m_qtTranslator);
            loaded = loaded || m_qtInstalled;
        }
    }

    emit languageChanged(m_current);
    return loaded;
}

} // namespace equilorien::desktop
