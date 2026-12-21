#include "app/LocalizationManager.h"

#include <QApplication>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QLibraryInfo>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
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

bool LocalizationManager::isRightToLeft(const QString &code)
{
    QString language = code;
    const int separator = language.indexOf(QRegularExpression(QStringLiteral("[-_]")));
    if (separator >= 0) {
        language = language.left(separator);
    }
    static const QSet<QString> rightToLeftLanguages = {
        QStringLiteral("ar"), QStringLiteral("arc"), QStringLiteral("ckb"), QStringLiteral("dv"),
        QStringLiteral("fa"), QStringLiteral("he"), QStringLiteral("ku"), QStringLiteral("ps"),
        QStringLiteral("sd"), QStringLiteral("ug"), QStringLiteral("ur"), QStringLiteral("yi")};
    return rightToLeftLanguages.contains(language.toLower());
}

Qt::LayoutDirection LocalizationManager::layoutDirection(const QString &code)
{
    return isRightToLeft(code) ? Qt::RightToLeft : Qt::LeftToRight;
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
    // Widgets, dialogs and the navigation list mirror themselves when the
    // layout direction is right-to-left; the stored data is never reordered.
    QGuiApplication::setLayoutDirection(layoutDirection(normalized));
    // Dates, numbers and collation follow the chosen language. This changes
    // presentation only: stored values keep their original semantics.
    QLocale::setDefault(QLocale(normalized == QLatin1String("zh-Hans") ? QStringLiteral("zh_CN")
                                                                      : normalized));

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
