#pragma once

#include <QDialog>
#include <QList>
#include <QMainWindow>
#include <QSet>
#include <QString>

#include "app/AppSettings.h"

class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QShortcut;
class QStackedWidget;
class QSystemTrayIcon;
class QAction;

namespace equilorien::desktop {

class LocalizationManager;
class ThemeManager;
class WorkspaceFacade;
class WorkspacePage;

struct Command {
    QString id;
    QString label;
};

// Small searchable command list opened with Ctrl+K.
class CommandPalette : public QDialog {
    Q_OBJECT
public:
    explicit CommandPalette(QWidget *parent = nullptr);

    void setCommands(const QList<Command> &commands);
    QString selectedCommand() const;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void filter(const QString &text);
    void activateCurrent();
    void activate(QListWidgetItem *item);

    QLineEdit *m_search = nullptr;
    QListWidget *m_list = nullptr;
    QString m_selected;
};

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(WorkspaceFacade *facade, QWidget *parent = nullptr);

    int workspaceCount() const;
    QString workspaceName(int index) const;
    int currentWorkspaceIndex() const;
    void navigateTo(int index);

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void buildUi();
    void buildSidebar(QWidget *sidebar);
    void buildPages();
    void createTray();
    void installShortcuts();
    void openCommandPalette();
    void handleCommand(const QString &id);
    void toggleTheme();
    void refreshWorkspaceStatus();
    void refreshAllPages();
    void openWorkspaceDialog();
    void checkReminders();
    void quitCompletely();
    void updateEditActions();
    WorkspacePage *currentPage() const;

    WorkspaceFacade *m_facade = nullptr;
    AppSettings m_settings;
    ThemeManager *m_theme = nullptr;
    LocalizationManager *m_localization = nullptr;
    QListWidget *m_nav = nullptr;
    QStackedWidget *m_stack = nullptr;
    QList<WorkspacePage *> m_pages;
    QSystemTrayIcon *m_tray = nullptr;
    QTimer *m_reminderTimer = nullptr;
    QSet<QString> m_remindedEntries;
    QSet<QString> m_remindedFollowUps;
    QLabel *m_workspaceLabel = nullptr;
    QLabel *m_workspaceDot = nullptr;
    QList<QShortcut *> m_shortcuts;
    QAction *m_undoAction = nullptr;
    QAction *m_redoAction = nullptr;
    bool m_forceQuit = false;
};

} // namespace equilorien::desktop
