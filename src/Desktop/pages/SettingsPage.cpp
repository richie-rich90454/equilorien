#include "pages/SettingsPage.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardItem>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimeEdit>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>

#include "app/AppSettings.h"
#include "app/LocalizationManager.h"
#include "app/ThemeManager.h"

#ifdef EQUILORIEN_HAS_BACKEND
#include "Core/Log.h"
#endif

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
    tabs->addTab(buildRemindersTab(), tr("Reminders"));
    tabs->addTab(buildBackupsTab(), tr("Backups"));
    tabs->addTab(buildImportExportTab(), tr("Import & export"));
#ifdef EQUILORIEN_HAS_BACKEND
    tabs->addTab(buildDiagnosticsTab(), tr("Diagnostics"));
#endif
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
    m_themeCombo->addItem(tr("High contrast"), QStringLiteral("high-contrast"));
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
        m_theme->setTheme(ThemeManager::themeFromName(value));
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

    layout->addWidget(note(tr("Shortcuts apply to the main window. Clear a shortcut field to disable it."), page));

    struct ShortcutRow {
        QString id;
        QString label;
        QString fallback;
    };
    const QList<ShortcutRow> rows{
        {QStringLiteral("commandPalette"), tr("Open command palette"), QStringLiteral("Ctrl+K")},
        {QStringLiteral("refresh"), tr("Refresh current workspace"), QStringLiteral("F5")},
        {QStringLiteral("theme"), tr("Toggle light or dark theme"), QStringLiteral("Ctrl+Shift+T")},
        {QStringLiteral("undo"), tr("Undo"), QStringLiteral("Ctrl+Z")},
        {QStringLiteral("redo"), tr("Redo"), QStringLiteral("Ctrl+Shift+Z")},
        {QStringLiteral("quit"), tr("Quit Equilorien"), QStringLiteral("Ctrl+Q")},
    };

    auto *form = new QFormLayout;
    for (const ShortcutRow &row : rows) {
        auto *editor = new QKeySequenceEdit(QKeySequence(m_settings->shortcut(row.id, row.fallback)), page);
        editor->setObjectName(QStringLiteral("shortcut-") + row.id);
        editor->setAccessibleName(row.label);
        auto *reset = new QPushButton(tr("Reset"), page);
        auto *line = new QWidget(page);
        auto *lineLayout = new QHBoxLayout(line);
        lineLayout->setContentsMargins(0, 0, 0, 0);
        lineLayout->addWidget(editor, 1);
        lineLayout->addWidget(reset);
        form->addRow(row.label, line);
        connect(editor, &QKeySequenceEdit::editingFinished, this, [this, editor, row] {
            m_settings->setShortcut(row.id, editor->keySequence().toString(QKeySequence::PortableText));
            emit shortcutsChanged();
        });
        connect(reset, &QPushButton::clicked, this, [this, editor, row] {
            editor->setKeySequence(QKeySequence(row.fallback));
            m_settings->setShortcut(row.id, row.fallback);
            emit shortcutsChanged();
        });
    }
    layout->addLayout(form);

    m_shortcutNote = note(tr("Workspace navigation stays on Ctrl+1 ... Ctrl+9. Arrow keys move inside the calendar grid; Home or T jumps to today."), page);
    layout->addWidget(m_shortcutNote);
    layout->addStretch(1);
    return page;
}

QWidget *SettingsPage::buildRemindersTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);

    auto *quiet = new SectionCard(tr("Quiet hours"), page);
    m_quietEnabled = new QCheckBox(tr("Do not deliver reminders during quiet hours"), quiet);
    auto *times = new QHBoxLayout;
    m_quietStart = new QTimeEdit(QTime(22, 0), quiet);
    m_quietEnd = new QTimeEdit(QTime(7, 0), quiet);
    m_quietStart->setAccessibleName(tr("Quiet hours start"));
    m_quietEnd->setAccessibleName(tr("Quiet hours end"));
    times->addWidget(new QLabel(tr("From"), quiet));
    times->addWidget(m_quietStart);
    times->addWidget(new QLabel(tr("to"), quiet));
    times->addWidget(m_quietEnd);
    times->addStretch(1);
    quiet->contentLayout()->addWidget(m_quietEnabled);
    quiet->contentLayout()->addLayout(times);
    m_quietNote = note(QString(), quiet);
    quiet->contentLayout()->addWidget(m_quietNote);
    layout->addWidget(quiet);

    layout->addWidget(new Banner(
        tr("Reminders are in-app only. They stop when Equilorien exits; nothing runs in the background."),
        Banner::Tone::Info, page));
    layout->addWidget(note(
        tr("Per-responsibility reminder preferences are available from the Reminders panel on the Today workspace."), page));
    layout->addStretch(1);

    auto storeQuietHours = [this] {
        const bool enabled = m_quietEnabled->isChecked();
        const QString error = m_facade->setQuietHours(
            enabled ? m_quietStart->time() : QTime(),
            enabled ? m_quietEnd->time() : QTime());
        m_quietNote->setText(error.isEmpty()
            ? (enabled ? tr("Quiet hours are stored in this workspace.") : tr("Quiet hours are off."))
            : error);
    };
    connect(m_quietEnabled, &QCheckBox::toggled, this, [this, storeQuietHours](bool enabled) {
        m_quietStart->setEnabled(enabled);
        m_quietEnd->setEnabled(enabled);
        storeQuietHours();
    });
    connect(m_quietStart, &QTimeEdit::timeChanged, this, [storeQuietHours](const QTime &) { storeQuietHours(); });
    connect(m_quietEnd, &QTimeEdit::timeChanged, this, [storeQuietHours](const QTime &) { storeQuietHours(); });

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
    m_verifyBackup = new QPushButton(tr("Verify a backup..."), page);
    m_verifyBackup->setEnabled(false);
    buttons->addWidget(m_verifyBackup);
    buttons->addStretch(1);
    layout->addLayout(buttons);

    m_verifyProgress = new QProgressBar(page);
    m_verifyProgress->setRange(0, 100);
    m_verifyProgress->setVisible(false);
    layout->addWidget(m_verifyProgress);
    m_verifyReport = note(QString(), page);
    layout->addWidget(m_verifyReport);
    m_verifyTimer = new QTimer(this);
    m_verifyTimer->setInterval(100);
    connect(m_verifyTimer, &QTimer::timeout, this, [this] {
        const int id = m_verifyJobId;
        if (id == 0) {
            m_verifyTimer->stop();
            return;
        }
        const BackgroundJobView job = m_facade->backgroundJob(id);
        if (job.running) {
            m_verifyProgress->setValue(static_cast<int>(job.progress * 100.0));
            return;
        }
        m_verifyTimer->stop();
        m_verifyJobId = 0;
        m_verifyProgress->setVisible(false);
        if (job.completed) {
            const QString report = m_facade->backupVerificationResult(id);
            m_verifyReport->setText(report.isEmpty()
                ? tr("The backup passed the integrity check.")
                : tr("Integrity check: %1").arg(report));
        } else if (job.cancelled) {
            m_verifyReport->setText(tr("The verification was cancelled."));
        } else {
            m_verifyReport->setText(job.error);
        }
    });
    connect(m_verifyBackup, &QPushButton::clicked, this, [this] {
        const QString backup = QFileDialog::getOpenFileName(
            this, tr("Choose a backup to verify"), QDir::homePath(),
            tr("Equilorien databases (*.db);;All files (*)"));
        if (backup.isEmpty()) {
            return;
        }
        const int job = m_facade->startBackupVerification(backup);
        if (job == 0) {
            m_verifyReport->setText(tr("Backup verification is not available in this build."));
            return;
        }
        m_verifyJobId = job;
        m_verifyProgress->setVisible(true);
        m_verifyProgress->setValue(0);
        m_verifyReport->setText(tr("Verifying %1 in the background...").arg(QFileInfo(backup).fileName()));
        m_verifyTimer->start();
    });

    auto *automaticRow = new QHBoxLayout;
    m_autoBackup = new QCheckBox(tr("Back up automatically when the workspace opens"), page);
    m_backupRetention = new QSpinBox(page);
    m_backupRetention->setRange(0, 1000);
    m_backupRetention->setSpecialValueText(tr("keep all"));
    auto *savePolicy = new QPushButton(tr("Save backup policy"), page);
    automaticRow->addWidget(m_autoBackup);
    automaticRow->addWidget(new QLabel(tr("Keep at most"), page));
    automaticRow->addWidget(m_backupRetention);
    automaticRow->addWidget(savePolicy);
    automaticRow->addStretch(1);
    layout->addLayout(automaticRow);
    auto *policyNote = note(
        tr("The automatic backup runs when a workspace opens. Retention only removes files this workspace created in its backup folder."),
        page);
    layout->addWidget(policyNote);
    connect(savePolicy, &QPushButton::clicked, this, [this, policyNote] {
        const QString error =
            m_facade->configureAutomaticBackup(m_autoBackup->isChecked(), m_backupRetention->value());
        policyNote->setText(error.isEmpty() ? tr("Backup policy stored.") : error);
        refresh();
    });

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

#ifdef EQUILORIEN_HAS_BACKEND
QWidget *SettingsPage::buildDiagnosticsTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);

    layout->addWidget(note(
        tr("The diagnostic report lists application, database, migration, solver and import events. "
           "Responsibility titles, calendar contents, contact data, grades and attachment paths are "
           "redacted before anything is written. Review the report before sharing it."),
        page));

    auto *review = new QPushButton(tr("Review and export diagnostics..."), page);
    layout->addWidget(review);
    layout->addStretch(1);

    connect(review, &QPushButton::clicked, this, [this] {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Diagnostics"));
        auto *dialogLayout = new QVBoxLayout(&dialog);
        auto *preview = new QPlainTextEdit(&dialog);
        preview->setReadOnly(true);
        preview->setPlainText(QString::fromStdString(core::Log::instance().diagnosticReport()));
        dialogLayout->addWidget(preview);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Close, &dialog);
        dialogLayout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, [this, &dialog] {
            const QString path = QFileDialog::getSaveFileName(
                &dialog, tr("Export diagnostics"), QDir::homePath() + QStringLiteral("/equilorien-diagnostics.txt"),
                tr("Text files (*.txt);;All files (*)"));
            if (path.isEmpty()) {
                return;
            }
            const auto status = core::Log::instance().exportDiagnostics(path.toStdString());
            if (!status.ok()) {
                QMessageBox::warning(&dialog, tr("Diagnostics"),
                                     QString::fromStdString(status.error().describe()));
                return;
            }
            QMessageBox::information(&dialog, tr("Diagnostics"), tr("The report was written to %1.").arg(path));
            dialog.accept();
        });
        dialog.exec();
    });
    return page;
}
#endif

QWidget *SettingsPage::buildImportExportTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);

    layout->addWidget(note(
        tr("Import is previewed and validated before anything is written. A successful import gets an id that can revert it later."),
        page));

    auto *kindRow = new QHBoxLayout;
    auto *kind = new QComboBox(page);
    const QList<QPair<QString, QString>> kinds{
        {tr("Responsibility"), QStringLiteral("responsibility")},
        {tr("Participant"), QStringLiteral("participant")},
        {tr("Availability"), QStringLiteral("availability")},
        {tr("Grade record"), QStringLiteral("grade-record")},
        {tr("Assessment"), QStringLiteral("assessment")},
        {tr("Calendar entry"), QStringLiteral("calendar-entry")},
        {tr("Resource"), QStringLiteral("resource")},
        {tr("Historical session"), QStringLiteral("historical-session")}};
    for (const auto &entry : kinds) {
        kind->addItem(entry.first, entry.second);
    }
    auto *path = new QLineEdit(page);
    path->setPlaceholderText(tr("Path to the CSV file"));
    auto *browse = new QPushButton(tr("Browse..."), page);
    auto *load = new QPushButton(tr("Load preview"), page);
    load->setProperty("primary", true);
    kindRow->addWidget(new QLabel(tr("Records"), page));
    kindRow->addWidget(kind);
    kindRow->addWidget(path, 1);
    kindRow->addWidget(browse);
    kindRow->addWidget(load);
    layout->addLayout(kindRow);

    auto *policyRow = new QHBoxLayout;
    auto *duplicatePolicy = new QComboBox(page);
    duplicatePolicy->addItem(tr("Skip duplicates"), QStringLiteral("skip"));
    duplicatePolicy->addItem(tr("Keep duplicates"), QStringLiteral("keep"));
    duplicatePolicy->addItem(tr("Replace duplicates"), QStringLiteral("replace"));
    duplicatePolicy->setItemData(2, tr("Replace needs an identity match that this workspace does not expose for every record kind."), Qt::ToolTipRole);
    // The item stays visible with its explanation but cannot be selected,
    // because the workspace has no update-by-identity path for every kind.
    duplicatePolicy->setItemData(2, 0, Qt::UserRole - 1);
    auto *missingPolicy = new QComboBox(page);
    missingPolicy->addItem(tr("Omit missing values"), QStringLiteral("omit"));
    missingPolicy->addItem(tr("Empty missing values"), QStringLiteral("empty"));
    missingPolicy->addItem(tr("Treat missing tokens literally"), QStringLiteral("literal"));
    policyRow->addWidget(new QLabel(tr("Duplicate policy"), page));
    policyRow->addWidget(duplicatePolicy);
    policyRow->addWidget(new QLabel(tr("Missing-value policy"), page));
    policyRow->addWidget(missingPolicy);
    policyRow->addStretch(1);
    layout->addLayout(policyRow);

    auto *mappingLabel = new QLabel(tr("Column mapping"), page);
    layout->addWidget(mappingLabel);
    auto *mapping = new QTableWidget(0, 2, page);
    mapping->setHorizontalHeaderLabels({tr("Target field"), tr("Source column")});
    mapping->horizontalHeader()->setStretchLastSection(true);
    mapping->verticalHeader()->setVisible(false);
    mapping->setMaximumHeight(180);
    layout->addWidget(mapping);

    auto *apply = new QPushButton(tr("Apply import"), page);
    apply->setEnabled(false);
    auto *importResult = note(QString(), page);
    auto *applyRow = new QHBoxLayout;
    applyRow->addWidget(apply);
    applyRow->addWidget(importResult, 1);
    layout->addLayout(applyRow);

    auto *preview = new DataTable({tr("Row"), tr("Values"), tr("Issues"), tr("Duplicate")},
                                  tr("No preview yet."), page);
    layout->addWidget(preview, 1);

    auto *batchRow = new QHBoxLayout;
    auto *batches = new QComboBox(page);
    auto *revert = new QPushButton(tr("Revert import"), page);
    auto *exportRecords = new QPushButton(tr("Export current records..."), page);
    batchRow->addWidget(new QLabel(tr("Applied imports"), page));
    batchRow->addWidget(batches, 1);
    batchRow->addWidget(revert);
    batchRow->addWidget(exportRecords);
    layout->addLayout(batchRow);

    // External calendar/CSV import through the background job runner: the
    // file is parsed on a worker thread and only written here afterwards.
    auto *externalRow = new QHBoxLayout;
    auto *externalImport = new QPushButton(tr("Import calendar file..."), page);
    auto *externalProgress = new QProgressBar(page);
    externalProgress->setRange(0, 100);
    externalProgress->setVisible(false);
    auto *externalCancel = new QPushButton(tr("Cancel"), page);
    externalCancel->setEnabled(false);
    externalRow->addWidget(externalImport);
    externalRow->addWidget(externalProgress, 1);
    externalRow->addWidget(externalCancel);
    layout->addLayout(externalRow);
    auto *externalTimer = new QTimer(page);
    externalTimer->setInterval(100);
    auto externalJob = std::make_shared<int>(0);
    connect(externalTimer, &QTimer::timeout, page,
            [this, externalJob, externalProgress, externalCancel, externalTimer] {
                if (*externalJob == 0) {
                    externalTimer->stop();
                    return;
                }
                const BackgroundJobView job = m_facade->backgroundJob(*externalJob);
                if (job.running) {
                    externalProgress->setValue(static_cast<int>(job.progress * 100.0));
                    return;
                }
                externalTimer->stop();
                externalProgress->setVisible(false);
                externalCancel->setEnabled(false);
                const int id = *externalJob;
                *externalJob = 0;
                if (job.completed) {
                    const QString error = m_facade->externalImportResult(id);
                    QMessageBox::information(this, tr("Import"),
                                             error.isEmpty() ? tr("The import was applied.")
                                                             : error);
                } else if (job.cancelled) {
                    QMessageBox::information(this, tr("Import"), tr("The import was cancelled."));
                } else {
                    QMessageBox::warning(this, tr("Import"),
                                         job.error.isEmpty() ? tr("The import failed.") : job.error);
                }
            });
    connect(externalImport, &QPushButton::clicked, page,
            [this, externalJob, externalTimer, externalProgress, externalCancel] {
                const QString file = QFileDialog::getOpenFileName(
                    this, tr("Import calendar data"), QDir::homePath(),
                    tr("Calendar or CSV files (*.ics *.csv);;All files (*)"));
                if (file.isEmpty()) {
                    return;
                }
                const int id = m_facade->startExternalImport(file);
                if (id == 0) {
                    QMessageBox::warning(this, tr("Import"),
                                         tr("The file cannot be imported here: only .ics and .csv are "
                                            "supported and the workspace must be writable."));
                    return;
                }
                *externalJob = id;
                externalProgress->setVisible(true);
                externalProgress->setValue(0);
                externalCancel->setEnabled(true);
                externalTimer->start();
            });
    connect(externalCancel, &QPushButton::clicked, page, [this, externalJob] {
        if (*externalJob != 0) {
            m_facade->cancelBackgroundJob(*externalJob);
        }
    });

    const auto readMapping = [mapping] {
        QMap<QString, QString> result;
        for (int row = 0; row < mapping->rowCount(); ++row) {
            const QString target = mapping->item(row, 0)->text();
            auto *source = qobject_cast<QComboBox *>(mapping->cellWidget(row, 1));
            if (source != nullptr && source->currentIndex() > 0) {
                result.insert(target, source->currentText());
            }
        }
        return result;
    };
    const auto refreshBatches = [this, batches] {
        const QString current = batches->currentData().toString();
        batches->clear();
        for (const QString &id : m_facade->importBatches()) {
            batches->addItem(id.left(8), id);
        }
        const int index = batches->findData(current);
        if (index >= 0) {
            batches->setCurrentIndex(index);
        }
    };
    const auto runPreview = [this, path, kind, mapping, duplicatePolicy, missingPolicy, preview, apply,
                             importResult] {
        preview->clear();
        apply->setEnabled(false);
        importResult->setText(QString());
        if (path->text().trimmed().isEmpty()) {
            preview->setEmptyMessage(tr("Choose a CSV file first."));
            return;
        }
        QMap<QString, QString> current;
        for (int row = 0; row < mapping->rowCount(); ++row) {
            const QString target = mapping->item(row, 0)->text();
            auto *source = qobject_cast<QComboBox *>(mapping->cellWidget(row, 1));
            if (source != nullptr && source->currentIndex() > 0) {
                current.insert(target, source->currentText());
            }
        }
        const CsvRecordPreviewView view = m_facade->previewRecordImport(
            path->text().trimmed(), kind->currentData().toString(), current,
            duplicatePolicy->currentData().toString(), missingPolicy->currentData().toString());
        if (!view.available) {
            preview->setEmptyMessage(view.error.isEmpty() ? tr("The file could not be previewed.") : view.error);
            return;
        }
        // Keep the mapping the preview was computed with.
        if (mapping->rowCount() == 0) {
            for (const QString &target : view.targetFields) {
                const int row = mapping->rowCount();
                mapping->insertRow(row);
                mapping->setItem(row, 0, new QTableWidgetItem(target));
                auto *source = new QComboBox(mapping);
                source->addItem(tr("(not mapped)"), QString());
                for (const QString &header : view.sourceHeaders) {
                    source->addItem(header, header);
                }
                const int match = source->findText(target, Qt::MatchFixedString | Qt::MatchCaseSensitive);
                if (match >= 0) {
                    source->setCurrentIndex(match);
                }
                mapping->setCellWidget(row, 1, source);
            }
        }
        for (const CsvRecordRowView &row : view.rows) {
            appendRow(preview, {QString::number(row.rowNumber), row.values, row.issues.join(QStringLiteral("; ")),
                                row.duplicate ? tr("Yes") : tr("No")});
        }
        apply->setEnabled(view.invalidRows == 0 && view.totalDataRows > 0);
        importResult->setText(tr("%1 row(s): %2 invalid, %3 duplicate.")
                                  .arg(view.totalDataRows)
                                  .arg(view.invalidRows)
                                  .arg(view.duplicateRows));
    };

    connect(browse, &QPushButton::clicked, page, [this, path] {
        const QString chosen = QFileDialog::getOpenFileName(
            this, tr("Choose a CSV file"), QDir::homePath(), tr("CSV files (*.csv);;All files (*)"));
        if (!chosen.isEmpty()) {
            path->setText(chosen);
        }
    });
    connect(kind, &QComboBox::currentIndexChanged, page, [mapping, preview, apply](int) {
        mapping->setRowCount(0);
        preview->clear();
        apply->setEnabled(false);
    });
    connect(load, &QPushButton::clicked, page, runPreview);
    connect(duplicatePolicy, &QComboBox::currentIndexChanged, page, [runPreview](int) { runPreview(); });
    connect(missingPolicy, &QComboBox::currentIndexChanged, page, [runPreview](int) { runPreview(); });
    connect(apply, &QPushButton::clicked, page, [this, path, kind, readMapping, duplicatePolicy,
                                                missingPolicy, importResult, refreshBatches, preview] {
        QString importId;
        const QString error = m_facade->applyRecordImport(
            path->text().trimmed(), kind->currentData().toString(), readMapping(),
            duplicatePolicy->currentData().toString(), missingPolicy->currentData().toString(), &importId);
        importResult->setText(error.isEmpty()
            ? tr("Imported. Import id: %1").arg(importId.isEmpty() ? tr("(none)") : importId)
            : error);
        refreshBatches();
        preview->clear();
    });
    connect(revert, &QPushButton::clicked, page, [this, batches, importResult, refreshBatches] {
        const QString id = batches->currentData().toString();
        if (id.isEmpty()) {
            importResult->setText(tr("There is no applied import to revert."));
            return;
        }
        const QString error = m_facade->revertImport(id);
        importResult->setText(error.isEmpty() ? tr("The import was reverted.") : error);
        refreshBatches();
    });
    connect(exportRecords, &QPushButton::clicked, page, [this, kind] {
        const QString target = QFileDialog::getSaveFileName(
            this, tr("Export records"), QDir::homePath() + QStringLiteral("/equilorien-export.csv"),
            tr("CSV files (*.csv);;All files (*)"));
        if (target.isEmpty()) {
            return;
        }
        const QString error = m_facade->exportRecordsToFile(kind->currentData().toString(), target);
        QMessageBox::information(this, tr("Export"),
                                 error.isEmpty() ? tr("Records written to %1.").arg(target) : error);
    });
    refreshBatches();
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
    syncQuietHours();

    const bool workspaceOpen = status.isOpen;
    if (m_backupButton != nullptr) {
        m_backupButton->setEnabled(workspaceOpen && m_facade->canEdit());
        m_backupButton->setToolTip(workspaceOpen
            ? tr("Write a consistent backup next to the database.")
            : tr("Open a workspace to create a backup."));
    }
    if (m_autoBackup != nullptr) {
        m_autoBackup->setEnabled(workspaceOpen && m_facade->canEdit());
        const QSignalBlocker blocker(m_backupRetention);
        m_autoBackup->setChecked(workspaceOpen && m_facade->automaticBackupEnabled());
        m_backupRetention->setValue(m_facade->backupRetention());
        m_backupRetention->setEnabled(workspaceOpen && m_facade->canEdit());
        if (m_verifyBackup != nullptr) {
            m_verifyBackup->setEnabled(workspaceOpen);
        }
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
{    const QSignalBlocker themeBlocker(m_themeCombo);
    const QSignalBlocker densityBlocker(m_densityCombo);
    const QSignalBlocker languageBlocker(m_languageCombo);

    m_themeCombo->setCurrentIndex(std::max(0, m_themeCombo->findData(
        ThemeManager::themeName(m_theme->theme()))));
    m_densityCombo->setCurrentIndex(std::max(0, m_densityCombo->findData(
        m_theme->density() == ThemeManager::Density::Compact ? QStringLiteral("compact") : QStringLiteral("comfortable"))));
    m_languageCombo->setCurrentIndex(std::max(0, m_languageCombo->findData(m_settings->language())));
}

void SettingsPage::syncQuietHours()
{
    if (m_quietEnabled == nullptr) {
        return;
    }
    const QPair<QTime, QTime> hours = m_facade->quietHours();
    const bool enabled = hours.first.isValid() && hours.second.isValid();
    const QSignalBlocker enabledBlocker(m_quietEnabled);
    const QSignalBlocker startBlocker(m_quietStart);
    const QSignalBlocker endBlocker(m_quietEnd);
    m_quietEnabled->setChecked(enabled);
    m_quietStart->setEnabled(enabled);
    m_quietEnd->setEnabled(enabled);
    if (enabled) {
        m_quietStart->setTime(hours.first);
        m_quietEnd->setTime(hours.second);
    }
}

} // namespace equilorien::desktop
