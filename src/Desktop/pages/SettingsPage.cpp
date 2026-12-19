#include "pages/SettingsPage.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStandardItem>
#include <QTabWidget>
#include <QVBoxLayout>

#include <algorithm>

#include "app/AppSettings.h"
#include "app/LocalizationManager.h"
#include "app/ThemeManager.h"

namespace equilorien::desktop {
namespace {

QLabel *note(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("pageSubtitle"));
    label->setWordWrap(true);
    return label;
}

void appendRow(DataTable *table, const QStringList &values)
{
    QList<QStandardItem *> row;
    for (const QString &value : values) {
        auto *item = new QStandardItem(value);
        item->setEditable(false);
        row << item;
    }
    table->model()->appendRow(row);
}

} // namespace

SettingsPage::SettingsPage(WorkspaceFacade *facade, ThemeManager *theme, AppSettings *settings,
                           LocalizationManager *localization, bool trayAvailable, QWidget *parent)
    : WorkspacePage(facade, parent)
    , m_theme(theme)
    , m_settings(settings)
    , m_localization(localization)
    , m_trayAvailable(trayAvailable)
{
    setObjectName(QStringLiteral("pageContent"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(14);

    layout->addWidget(new PageHeader(tr("Settings"),
                                     tr("Appearance, language, workspace and behavior."), this));

    auto *tabs = new QTabWidget(this);
    tabs->addTab(buildAppearanceTab(), tr("Appearance"));
    tabs->addTab(buildWorkspaceTab(), tr("Workspace"));
    tabs->addTab(buildShortcutsTab(), tr("Shortcuts"));
    tabs->addTab(buildBackupsTab(), tr("Backups"));
    tabs->addTab(buildAboutTab(), tr("About"));
    layout->addWidget(tabs, 1);

    connect(m_theme, &ThemeManager::themeChanged, this, [this] { syncAppearanceCombos(); });
    connect(m_theme, &ThemeManager::densityChanged, this, [this] { syncAppearanceCombos(); });

    refresh();
}

QWidget *SettingsPage::buildAppearanceTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);

    auto *appearance = new SectionCard(tr("Appearance"), page);
    auto *form = new QFormLayout;
    m_themeCombo = new QComboBox(appearance);
    m_themeCombo->addItem(tr("Light"), QStringLiteral("light"));
    m_themeCombo->addItem(tr("Dark"), QStringLiteral("dark"));
    m_densityCombo = new QComboBox(appearance);
    m_densityCombo->addItem(tr("Comfortable"), QStringLiteral("comfortable"));
    m_densityCombo->addItem(tr("Compact"), QStringLiteral("compact"));
    form->addRow(tr("Theme"), m_themeCombo);
    form->addRow(tr("Density"), m_densityCombo);
    appearance->contentLayout()->addLayout(form);
    layout->addWidget(appearance);

    auto *language = new SectionCard(tr("Language"), page);
    m_languageCombo = new QComboBox(language);
    for (const QString &code : LocalizationManager::supportedLanguages()) {
        m_languageCombo->addItem(LocalizationManager::displayName(code), code);
    }
    language->contentLayout()->addWidget(m_languageCombo);
    m_languageNote = note(tr("Translations load from the translations folder next to the application. Missing catalogs fall back to English."), language);
    language->contentLayout()->addWidget(m_languageNote);
    layout->addWidget(language);
    layout->addStretch(1);

    m_themeCombo->setCurrentIndex(std::max(0, m_themeCombo->findData(m_settings->theme())));
    m_densityCombo->setCurrentIndex(std::max(0, m_densityCombo->findData(m_settings->density())));
    m_languageCombo->setCurrentIndex(std::max(0, m_languageCombo->findData(m_settings->language())));

    connect(m_themeCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        const QString value = m_themeCombo->currentData().toString();
        m_settings->setTheme(value);
        m_theme->setTheme(value == QLatin1String("dark") ? ThemeManager::Theme::Dark
                                                         : ThemeManager::Theme::Light);
    });
    connect(m_densityCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        const QString value = m_densityCombo->currentData().toString();
        m_settings->setDensity(value);
        m_theme->setDensity(value == QLatin1String("compact") ? ThemeManager::Density::Compact
                                                              : ThemeManager::Density::Comfortable);
    });
    connect(m_languageCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        const QString code = m_languageCombo->currentData().toString();
        m_settings->setLanguage(code);
        const bool loaded = m_localization->apply(code);
        m_languageNote->setText(loaded
            ? tr("Language applied. Some open views keep their current text until they are reopened.")
            : tr("No translation catalog was found; English text is shown."));
    });

    return page;
}

QWidget *SettingsPage::buildWorkspaceTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);

    auto *workspace = new SectionCard(tr("Workspace database"), page);
    auto *form = new QFormLayout;
    m_databaseLocation = new QLineEdit(workspace);
    m_databaseLocation->setReadOnly(true);
    m_chooseDatabase = new QPushButton(tr("Choose..."), workspace);
    connect(m_chooseDatabase, &QPushButton::clicked, this, [this] {
        const QString suggestion = m_settings->databaseLocation().isEmpty()
            ? QDir::homePath() + QStringLiteral("/Equilorien.db")
            : m_settings->databaseLocation();
        const QString path = QFileDialog::getSaveFileName(
            this,
            tr("Open or create an Equilorien workspace"),
            suggestion,
            tr("Equilorien databases (*.db);;All files (*)"));
        if (path.isEmpty()) {
            return;
        }
        const QString error = m_facade->openWorkspace(path);
        if (!error.isEmpty()) {
            QMessageBox::warning(this, tr("Workspace"), error);
            return;
        }
        m_settings->setDatabaseLocation(path);
        refresh();
        emit workspaceChanged();
    });
    auto *locationRow = new QWidget(workspace);
    auto *locationLayout = new QHBoxLayout(locationRow);
    locationLayout->setContentsMargins(0, 0, 0, 0);
    locationLayout->addWidget(m_databaseLocation, 1);
    locationLayout->addWidget(m_chooseDatabase);
    form->addRow(tr("Location"), locationRow);
    workspace->contentLayout()->addLayout(form);
    workspace->contentLayout()->addWidget(note(
        tr("Portable mode keeps settings, logs, cache and backups beside the application. The database location remains yours to choose."),
        workspace));
    layout->addWidget(workspace);

    auto *behavior = new SectionCard(tr("Window behavior"), page);
    m_closeToTray = new QCheckBox(tr("Keep running in the system tray when the window is closed"), behavior);
    m_closeToTray->setChecked(m_settings->closeToTray());
    m_closeToTray->setEnabled(m_trayAvailable);
    m_trayNote = note(m_trayAvailable
        ? tr("Quit from the tray menu exits completely. Closing the window quits unless the option above is enabled.")
        : tr("The system tray is not available on this desktop, so closing the window quits."), behavior);
    behavior->contentLayout()->addWidget(m_closeToTray);
    behavior->contentLayout()->addWidget(m_trayNote);
    layout->addWidget(behavior);
    layout->addStretch(1);

    connect(m_closeToTray, &QCheckBox::toggled, this, [this](bool enabled) {
        m_settings->setCloseToTray(enabled);
    });

    return page;
}

QWidget *SettingsPage::buildShortcutsTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);

    layout->addWidget(note(tr("Shortcuts are fixed in this build. They work from anywhere in the main window."), page));
    auto *table = new DataTable({tr("Action"), tr("Shortcut")},
                                 tr("No shortcuts."), page);
    appendRow(table, {tr("Open command palette"), tr("Ctrl+K")});
    appendRow(table, {tr("Switch workspace"), tr("Ctrl+1 ... Ctrl+9")});
    appendRow(table, {tr("Refresh current workspace"), tr("F5")});
    appendRow(table, {tr("Toggle light or dark theme"), tr("Ctrl+Shift+T")});
    appendRow(table, {tr("Quit Equilorien"), tr("Ctrl+Q")});
    appendRow(table, {tr("Move in the calendar grid"), tr("Arrow keys, Page Up, Page Down")});
    appendRow(table, {tr("Jump to today in the calendar grid"), tr("Home or T")});
    layout->addWidget(table, 1);
    return page;
}

QWidget *SettingsPage::buildBackupsTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);

    layout->addWidget(note(tr("Backups are written next to the workspace database. Restoring a backup is an explicit action."), page));
    m_backupButton = new QPushButton(tr("Back up now"), page);
    m_backupButton->setEnabled(false);
    m_restoreButton = new QPushButton(tr("Restore to new location..."), page);
    m_restoreButton->setEnabled(false);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(m_backupButton);
    buttons->addWidget(m_restoreButton);
    buttons->addStretch(1);
    layout->addLayout(buttons);

    connect(m_backupButton, &QPushButton::clicked, this, [this] {
        const QString error = m_facade->createBackup();
        if (!error.isEmpty()) {
            QMessageBox::warning(this, tr("Backup"), error);
        }
        refresh();
    });
    connect(m_restoreButton, &QPushButton::clicked, this, [this] {
        const QString backup = QFileDialog::getOpenFileName(
            this,
            tr("Choose a backup"),
            QDir::homePath(),
            tr("Equilorien databases (*.db);;All files (*)"));
        if (backup.isEmpty()) {
            return;
        }
        const QString target = QFileDialog::getSaveFileName(
            this,
            tr("Restore to new location"),
            QDir::homePath() + QStringLiteral("/Equilorien-restored.db"),
            tr("Equilorien databases (*.db);;All files (*)"));
        if (target.isEmpty()) {
            return;
        }
        const QString error = m_facade->restoreBackupTo(backup, target);
        if (!error.isEmpty()) {
            QMessageBox::warning(this, tr("Restore"), error);
        } else {
            QMessageBox::information(this, tr("Restore"), tr("The backup was restored to %1.").arg(target));
        }
    });

    m_backups = new DataTable({tr("File"), tr("Created"), tr("Size")},
                               tr("No backups yet."), page);
    layout->addWidget(m_backups, 1);
    return page;
}

QWidget *SettingsPage::buildAboutTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(8);

    auto *name = new QLabel(QStringLiteral("Equilorien"), page);
    name->setObjectName(QStringLiteral("pageTitle"));
    layout->addWidget(name);
    layout->addWidget(note(tr("Universal personal planning, decision optimization and resource allocation."), page));
    layout->addWidget(note(tr("Version %1").arg(QCoreApplication::applicationVersion().isEmpty()
                                                  ? QStringLiteral("0.1.0")
                                                  : QCoreApplication::applicationVersion()), page));
    layout->addWidget(note(tr("Qt %1 (built with %2). The desktop shell uses Qt 6 Widgets only.")
                               .arg(QString::fromLatin1(qVersion()), QString::fromLatin1(QT_VERSION_STR)), page));
    layout->addWidget(note(tr("No data is shown unless a workspace provides it."), page));
    layout->addStretch(1);
    return page;
}

void SettingsPage::refresh()
{
    const WorkspaceStatus status = m_facade->status();
    if (status.isOpen && !status.location.isEmpty()) {
        m_databaseLocation->setText(status.location);
        m_databaseLocation->setToolTip(status.location);
    } else if (!m_settings->databaseLocation().isEmpty()) {
        m_databaseLocation->setText(tr("%1 (not open)").arg(m_settings->databaseLocation()));
        m_databaseLocation->setToolTip(m_settings->databaseLocation());
    } else {
        m_databaseLocation->setText(tr("No workspace open"));
        m_databaseLocation->setToolTip(QString());
    }

    syncAppearanceCombos();

    const bool workspaceOpen = status.isOpen;
    if (m_backupButton != nullptr) {
        m_backupButton->setEnabled(workspaceOpen && m_facade->canEdit());
        m_backupButton->setToolTip(workspaceOpen
            ? tr("Write a consistent backup next to the database.")
            : tr("Open a workspace to create a backup."));
    }
    if (m_backups != nullptr) {
        m_backups->clear();
        const QList<WorkspaceFacade::BackupEntry> stored = m_facade->backups();
        for (const WorkspaceFacade::BackupEntry &backup : stored) {
            appendRow(m_backups,
                      {QFileInfo(backup.path).fileName(),
                       backup.date.toString(Qt::ISODate),
                       QLocale().formattedDataSize(backup.sizeBytes)});
        }
        if (m_restoreButton != nullptr) {
            m_restoreButton->setEnabled(!stored.isEmpty());
        }
    }
}

void SettingsPage::syncAppearanceCombos()
{
    const QSignalBlocker themeBlocker(m_themeCombo);
    const QSignalBlocker densityBlocker(m_densityCombo);
    const QSignalBlocker languageBlocker(m_languageCombo);

    m_themeCombo->setCurrentIndex(std::max(0, m_themeCombo->findData(
        m_theme->theme() == ThemeManager::Theme::Dark ? QStringLiteral("dark") : QStringLiteral("light"))));
    m_densityCombo->setCurrentIndex(std::max(0, m_densityCombo->findData(
        m_theme->density() == ThemeManager::Density::Compact ? QStringLiteral("compact") : QStringLiteral("comfortable"))));
    m_languageCombo->setCurrentIndex(std::max(0, m_languageCombo->findData(m_settings->language())));
}

} // namespace equilorien::desktop
