#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTranslator>
#include <Qt>

namespace equilorien::desktop {

// Loads Qt and application translations when they are available and silently
// falls back to the English source strings when they are not. No .qm file is
// required for the application to run.
class LocalizationManager : public QObject {
    Q_OBJECT
public:
    explicit LocalizationManager(QObject *parent = nullptr);

    static QStringList supportedLanguages();      // "en", "zh-Hans", "de"
    static QString displayName(const QString &code);
    // Right-to-left scripts are recognized by language even when no catalog is
    // installed yet, so layouts and navigation can mirror correctly.
    static bool isRightToLeft(const QString &code);
    static Qt::LayoutDirection layoutDirection(const QString &code);

    QString currentLanguage() const;
    bool apply(const QString &code);

signals:
    void languageChanged(const QString &code);

private:
    QTranslator m_appTranslator;
    QTranslator m_qtTranslator;
    bool m_appInstalled = false;
    bool m_qtInstalled = false;
    QString m_current = QStringLiteral("en");
};

} // namespace equilorien::desktop
