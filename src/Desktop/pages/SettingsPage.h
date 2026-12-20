#pragma once

#include "widgets/CommonWidgets.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTimeEdit;

namespace equilorien::desktop {

class AppSettings;
class DataTable;
class LocalizationManager;
class ThemeManager;

class SettingsPage : public WorkspacePage {
    Q_OBJECT
public:
    SettingsPage(WorkspaceFacade *facade, ThemeManager *theme, AppSettings *settings,
                 LocalizationManager *localization, bool trayAvailable, QWidget *parent = nullptr);

    void refresh() override;

signals:
    // Emitted after a different workspace database was opened successfully.
    void workspaceChanged();
    // Emitted when a keyboard shortcut override was stored.
    void shortcutsChanged();

private:
    QWidget *buildAppearanceTab();
    QWidget *buildWorkspaceTab();
    QWidget *buildShortcutsTab();
    QWidget *buildRemindersTab();
    QWidget *buildBackupsTab();
#ifdef EQUILORIEN_HAS_BACKEND
    QWidget *buildDiagnosticsTab();
#endif
    QWidget *buildAboutTab();
    void syncAppearanceCombos();
    void syncQuietHours();

    ThemeManager *m_theme = nullptr;
    AppSettings *m_settings = nullptr;
    LocalizationManager *m_localization = nullptr;
    bool m_trayAvailable = false;

    QComboBox *m_themeCombo = nullptr;
    QComboBox *m_densityCombo = nullptr;
    QComboBox *m_languageCombo = nullptr;
    QLabel *m_languageNote = nullptr;
    QLineEdit *m_databaseLocation = nullptr;
    QPushButton *m_chooseDatabase = nullptr;
    QCheckBox *m_closeToTray = nullptr;
    QLabel *m_trayNote = nullptr;
    QPushButton *m_backupButton = nullptr;
    QPushButton *m_restoreButton = nullptr;
    DataTable *m_backups = nullptr;
    QCheckBox *m_quietEnabled = nullptr;
    QTimeEdit *m_quietStart = nullptr;
    QTimeEdit *m_quietEnd = nullptr;
    QLabel *m_quietNote = nullptr;
    QLabel *m_shortcutNote = nullptr;
};

} // namespace equilorien::desktop
