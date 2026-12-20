#include "app/MainWindow.h"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QFileDialog>
#include <QMessageBox>
#include <QStandardPaths>
#include <QDate>
#include <QLocale>
#include <QTime>
#include <QTimer>
#include <QPainter>
#include <QPixmap>
#include <QScrollArea>
#include <QShortcut>
#include <QStackedWidget>
#include <QStyle>
#include <QSystemTrayIcon>
#include <QVBoxLayout>

#include <map>
#include <functional>

#include "app/LocalizationManager.h"
#include "app/ThemeManager.h"
#include "core/ReminderEngine.h"
#include "core/WorkspaceFacade.h"
#include "pages/AcademicsPage.h"
#include "pages/CalendarPage.h"
#include "pages/CoordinationPage.h"
#include "pages/DecisionsPage.h"
#include "pages/InsightsPage.h"
#include "pages/ResponsibilitiesPage.h"
#include "pages/ScenariosPage.h"
#include "pages/SettingsPage.h"
#include "pages/TodayPage.h"
#include "widgets/CommonWidgets.h"

namespace equilorien::desktop {
namespace {

QIcon makeAppIcon()
{
    QPixmap pixmap(64, 64);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setBrush(QColor(0x32, 0x55, 0xA4));
    painter.setPen(Qt::NoPen);
    painter.drawRoundedRect(QRectF(4, 4, 56, 56), 14, 14);
    QFont font = painter.font();
    font.setBold(true);
    font.setPixelSize(34);
    painter.setFont(font);
    painter.setPen(Qt::white);
    painter.drawText(QRectF(4, 4, 56, 56), Qt::AlignCenter, QStringLiteral("E"));
    return QIcon(pixmap);
}

void repolish(QWidget *widget)
{
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
}

} // namespace

// -- CommandPalette ---------------------------------------------------------
CommandPalette::CommandPalette(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Command palette"));
    setModal(true);
    resize(520, 360);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(8);

    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(tr("Search commands..."));
    m_search->setClearButtonEnabled(true);
    m_search->installEventFilter(this);
    layout->addWidget(m_search);

    m_list = new QListWidget(this);
    m_list->setAccessibleName(tr("Commands"));
    layout->addWidget(m_list, 1);

    connect(m_search, &QLineEdit::textChanged, this, &CommandPalette::filter);
    connect(m_search, &QLineEdit::returnPressed, this, &CommandPalette::activateCurrent);
    connect(m_list, &QListWidget::itemActivated, this, &CommandPalette::activate);
}

void CommandPalette::setCommands(const QList<Command> &commands)
{
    m_list->clear();
    for (const Command &command : commands) {
        auto *item = new QListWidgetItem(command.label, m_list);
        item->setData(Qt::UserRole, command.id);
    }
    filter(QString());
    if (m_list->count() > 0) {
        m_list->setCurrentRow(0);
    }
    m_search->setFocus();
}

QString CommandPalette::selectedCommand() const
{
    return m_selected;
}

bool CommandPalette::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_search && event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Down || key->key() == Qt::Key_Up) {
            const int step = key->key() == Qt::Key_Down ? 1 : -1;
            for (int row = m_list->currentRow() + step; row >= 0 && row < m_list->count(); row += step) {
                if (!m_list->item(row)->isHidden()) {
                    m_list->setCurrentRow(row);
                    break;
                }
            }
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}

void CommandPalette::filter(const QString &text)
{
    const QString needle = text.trimmed();
    for (int row = 0; row < m_list->count(); ++row) {
        QListWidgetItem *item = m_list->item(row);
        item->setHidden(!needle.isEmpty() && !item->text().contains(needle, Qt::CaseInsensitive));
    }
    for (int row = 0; row < m_list->count(); ++row) {
        if (!m_list->item(row)->isHidden()) {
            m_list->setCurrentRow(row);
            return;
        }
    }
    m_list->setCurrentRow(-1);
}

void CommandPalette::activateCurrent()
{
    QListWidgetItem *item = m_list->currentItem();
    if (item != nullptr && !item->isHidden()) {
        activate(item);
    }
}

void CommandPalette::activate(QListWidgetItem *item)
{
    if (item == nullptr) {
        return;
    }
    m_selected = item->data(Qt::UserRole).toString();
    accept();
}

// -- MainWindow -------------------------------------------------------------
MainWindow::MainWindow(WorkspaceFacade *facade, QWidget *parent)
    : QMainWindow(parent)
    , m_facade(facade)
{
    Q_ASSERT(m_facade != nullptr);

    m_theme = new ThemeManager(this);
    m_localization = new LocalizationManager(this);
    m_theme->setTheme(m_settings.theme() == QLatin1String("dark") ? ThemeManager::Theme::Dark
                                                                  : ThemeManager::Theme::Light);
    m_theme->setDensity(m_settings.density() == QLatin1String("compact")
                            ? ThemeManager::Density::Compact
                            : ThemeManager::Density::Comfortable);
    m_theme->apply();
    m_localization->apply(m_settings.language());

    createTray();
    buildUi();
    installShortcuts();

    // Reminders exist only while the application runs; no background daemon.
    m_reminderTimer = new QTimer(this);
    m_reminderTimer->setInterval(60'000);
    connect(m_reminderTimer, &QTimer::timeout, this, &MainWindow::checkReminders);
    m_reminderTimer->start();
    checkReminders();
}

int MainWindow::workspaceCount() const
{
    return static_cast<int>(m_pages.size());
}

QString MainWindow::workspaceName(int index) const
{
    if (index < 0 || index >= m_nav->count()) {
        return QString();
    }
    return m_nav->item(index)->text();
}

int MainWindow::currentWorkspaceIndex() const
{
    return m_stack->currentIndex();
}

void MainWindow::navigateTo(int index)
{
    if (index < 0 || index >= m_stack->count()) {
        return;
    }
    m_stack->setCurrentIndex(index);
    if (m_nav->currentRow() != index) {
        m_nav->setCurrentRow(index);
    }
}

WorkspacePage *MainWindow::currentPage() const
{
    const int index = m_stack->currentIndex();
    return index >= 0 && index < m_pages.size() ? m_pages.at(index) : nullptr;
}

void MainWindow::buildUi()
{
    setWindowTitle(QStringLiteral("Equilorien"));
    setWindowIcon(makeAppIcon());
    resize(1280, 820);
    setMinimumSize(980, 640);

    auto *central = new QWidget(this);
    auto *layout = new QHBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *sidebar = new QFrame(central);
    sidebar->setObjectName(QStringLiteral("sidebar"));
    sidebar->setFixedWidth(232);
    buildSidebar(sidebar);
    layout->addWidget(sidebar);

    m_stack = new QStackedWidget(central);
    m_stack->setObjectName(QStringLiteral("workspaceStack"));
    layout->addWidget(m_stack, 1);

    setCentralWidget(central);
    buildPages();

    auto *workspaceMenu = menuBar()->addMenu(tr("&Workspace"));
    auto *openAction = workspaceMenu->addAction(tr("Open or create workspace..."));
    openAction->setShortcut(QKeySequence::Open);
    connect(openAction, &QAction::triggered, this, &MainWindow::openWorkspaceDialog);
    workspaceMenu->addSeparator();
    auto *quitAction = workspaceMenu->addAction(tr("Quit"));
    connect(quitAction, &QAction::triggered, this, &MainWindow::quitCompletely);

    auto *editMenu = menuBar()->addMenu(tr("&Edit"));
    m_undoAction = editMenu->addAction(tr("Undo"));
    m_redoAction = editMenu->addAction(tr("Redo"));
    connect(m_undoAction, &QAction::triggered, this, [this] {
        const QString error = m_facade->undo();
        if (!error.isEmpty()) {
            QMessageBox::information(this, tr("Undo"), error);
        }
        refreshAllPages();
        updateEditActions();
    });
    connect(m_redoAction, &QAction::triggered, this, [this] {
        const QString error = m_facade->redo();
        if (!error.isEmpty()) {
            QMessageBox::information(this, tr("Redo"), error);
        }
        refreshAllPages();
        updateEditActions();
    });
    connect(editMenu, &QMenu::aboutToShow, this, &MainWindow::updateEditActions);
    updateEditActions();

    connect(m_nav, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0) {
            m_stack->setCurrentIndex(row);
        }
    });
    connect(m_stack, &QStackedWidget::currentChanged, this, [this](int index) {
        if (index >= 0 && index < m_pages.size()) {
            m_pages.at(index)->refresh();
        }
    });

    navigateTo(0);
    refreshWorkspaceStatus();
}

void MainWindow::buildSidebar(QWidget *sidebar)
{
    auto *layout = new QVBoxLayout(sidebar);
    layout->setContentsMargins(14, 18, 14, 14);
    layout->setSpacing(10);

    auto *wordmark = new QLabel(QStringLiteral("Equilorien"), sidebar);
    wordmark->setObjectName(QStringLiteral("wordmark"));
    layout->addWidget(wordmark);

    auto *tagline = new QLabel(tr("Personal planning"), sidebar);
    tagline->setObjectName(QStringLiteral("wordmarkSub"));
    layout->addWidget(tagline);
    layout->addSpacing(12);

    m_nav = new QListWidget(sidebar);
    m_nav->setObjectName(QStringLiteral("workspaceNav"));
    m_nav->setFrameShape(QFrame::NoFrame);
    m_nav->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_nav->setAccessibleName(tr("Workspaces"));
    const QStringList names = {tr("Today"), tr("Calendar"), tr("Responsibilities"), tr("Decisions"),
                               tr("Academics"), tr("Scenarios"), tr("Coordination"), tr("Insights"),
                               tr("Settings")};
    for (const QString &name : names) {
        m_nav->addItem(name);
    }
    layout->addWidget(m_nav, 1);

    auto *statusBox = new QFrame(sidebar);
    statusBox->setObjectName(QStringLiteral("workspaceStatus"));
    auto *statusLayout = new QHBoxLayout(statusBox);
    statusLayout->setContentsMargins(10, 8, 10, 8);
    statusLayout->setSpacing(6);
    m_workspaceDot = new QLabel(QStringLiteral("\u25CF"), statusBox);
    m_workspaceDot->setObjectName(QStringLiteral("workspaceDot"));
    m_workspaceLabel = new QLabel(statusBox);
    m_workspaceLabel->setObjectName(QStringLiteral("workspaceStatusText"));
    m_workspaceLabel->setWordWrap(true);
    statusLayout->addWidget(m_workspaceDot, 0, Qt::AlignTop);
    statusLayout->addWidget(m_workspaceLabel, 1);
    layout->addWidget(statusBox);

    auto *version = new QLabel(tr("Desktop shell %1").arg(QCoreApplication::applicationVersion().isEmpty()
                                                              ? QStringLiteral("0.1.0")
                                                              : QCoreApplication::applicationVersion()),
                              sidebar);
    version->setObjectName(QStringLiteral("versionLabel"));
    layout->addWidget(version);
}

void MainWindow::buildPages()
{
    auto *settingsPage =
        new SettingsPage(m_facade, m_theme, &m_settings, m_localization, m_tray != nullptr);
    connect(settingsPage, &SettingsPage::workspaceChanged, this, [this] {
        refreshWorkspaceStatus();
        refreshAllPages();
    });
    connect(settingsPage, &SettingsPage::shortcutsChanged, this, &MainWindow::installShortcuts);
    auto *todayPage = new TodayPage(m_facade);
    auto *responsibilitiesPage = new ResponsibilitiesPage(m_facade);
    connect(todayPage, &TodayPage::openResponsibilityRequested, this, [this, responsibilitiesPage](const QString &id) {
        navigateTo(2);
        responsibilitiesPage->selectResponsibility(id);
    });
    m_pages = {todayPage, new CalendarPage(m_facade),
               responsibilitiesPage, new DecisionsPage(m_facade),
               new AcademicsPage(m_facade), new ScenariosPage(m_facade),
               new CoordinationPage(m_facade), new InsightsPage(m_facade),
               settingsPage};

    for (WorkspacePage *page : m_pages) {
        auto *scroll = new QScrollArea(this);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setWidget(page);
        m_stack->addWidget(scroll);
    }
}

void MainWindow::createTray()
{
    if (!QSystemTrayIcon::isSystemTrayAvailable()) {
        return;
    }
    m_tray = new QSystemTrayIcon(makeAppIcon(), this);
    m_tray->setToolTip(QStringLiteral("Equilorien"));

    auto *menu = new QMenu(this);
    auto *showAction = menu->addAction(tr("Show Equilorien"));
    menu->addSeparator();
    auto *quitAction = menu->addAction(tr("Quit Equilorien"));
    m_tray->setContextMenu(menu);

    connect(showAction, &QAction::triggered, this, [this] {
        showNormal();
        raise();
        activateWindow();
    });
    connect(quitAction, &QAction::triggered, this, &MainWindow::quitCompletely);
    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
            showNormal();
            raise();
            activateWindow();
        }
    });
    m_tray->show();
}

void MainWindow::installShortcuts()
{
    qDeleteAll(m_shortcuts);
    m_shortcuts.clear();

    auto add = [this](const QString &action, const QString &fallback, const std::function<void()> &handler) {
        const QString sequence = m_settings.shortcut(action, fallback);
        if (sequence.isEmpty()) {
            return;
        }
        auto *shortcut = new QShortcut(QKeySequence(sequence), this);
        connect(shortcut, &QShortcut::activated, this, handler);
        m_shortcuts.push_back(shortcut);
    };

    add(QStringLiteral("commandPalette"), QStringLiteral("Ctrl+K"), [this] { openCommandPalette(); });
    add(QStringLiteral("theme"), QStringLiteral("Ctrl+Shift+T"), [this] { toggleTheme(); });
    add(QStringLiteral("quit"), QStringLiteral("Ctrl+Q"), [this] { quitCompletely(); });
    add(QStringLiteral("refresh"), QStringLiteral("F5"), [this] {
        if (WorkspacePage *page = currentPage()) {
            page->refresh();
        }
        updateEditActions();
    });

    for (int index = 0; index < 9; ++index) {
        auto *shortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+%1").arg(index + 1)), this);
        connect(shortcut, &QShortcut::activated, this, [this, index] { navigateTo(index); });
        m_shortcuts.push_back(shortcut);
    }

    if (m_undoAction != nullptr) {
        m_undoAction->setShortcut(QKeySequence(m_settings.shortcut(
            QStringLiteral("undo"), QStringLiteral("Ctrl+Z"))));
    }
    if (m_redoAction != nullptr) {
        m_redoAction->setShortcut(QKeySequence(m_settings.shortcut(
            QStringLiteral("redo"), QStringLiteral("Ctrl+Shift+Z"))));
    }
    updateEditActions();
}

void MainWindow::updateEditActions()
{
    if (m_undoAction == nullptr || m_redoAction == nullptr) {
        return;
    }
    const bool undoable = m_facade->canUndo();
    const bool redoable = m_facade->canRedo();
    m_undoAction->setEnabled(undoable);
    m_redoAction->setEnabled(redoable);
    const QString undoLabel = m_facade->undoLabel();
    const QString redoLabel = m_facade->redoLabel();
    m_undoAction->setText(undoable && !undoLabel.isEmpty() ? tr("Undo %1").arg(undoLabel) : tr("Undo"));
    m_redoAction->setText(redoable && !redoLabel.isEmpty() ? tr("Redo %1").arg(redoLabel) : tr("Redo"));
    m_undoAction->setToolTip(undoable ? QString() : tr("Nothing to undo in this workspace."));
    m_redoAction->setToolTip(redoable ? QString() : tr("Nothing to redo in this workspace."));
}

void MainWindow::openCommandPalette()
{
    CommandPalette palette(this);
    QList<Command> commands;
    for (int index = 0; index < workspaceCount(); ++index) {
        commands.append({QStringLiteral("page:%1").arg(index),
                         tr("Go to %1").arg(workspaceName(index))});
    }
    commands.append({QStringLiteral("action:theme"), tr("Toggle light or dark theme")});
    commands.append({QStringLiteral("action:refresh"), tr("Refresh current workspace")});
    commands.append({QStringLiteral("action:quit"), tr("Quit Equilorien")});
    palette.setCommands(commands);

    if (palette.exec() == QDialog::Accepted) {
        handleCommand(palette.selectedCommand());
    }
}

void MainWindow::handleCommand(const QString &id)
{
    if (id.startsWith(QLatin1String("page:"))) {
        navigateTo(id.mid(5).toInt());
    } else if (id == QLatin1String("action:theme")) {
        toggleTheme();
    } else if (id == QLatin1String("action:refresh")) {
        if (WorkspacePage *page = currentPage()) {
            page->refresh();
        }
    } else if (id == QLatin1String("action:quit")) {
        quitCompletely();
    }
}

void MainWindow::toggleTheme()
{
    const bool toDark = m_theme->theme() == ThemeManager::Theme::Light;
    m_theme->setTheme(toDark ? ThemeManager::Theme::Dark : ThemeManager::Theme::Light);
    m_settings.setTheme(toDark ? QStringLiteral("dark") : QStringLiteral("light"));
}

void MainWindow::refreshWorkspaceStatus()
{
    const WorkspaceStatus status = m_facade->status();
    m_workspaceLabel->setText(status.isOpen
        ? (status.name.isEmpty() ? tr("Workspace open") : status.name)
        : tr("No workspace open"));
    m_workspaceLabel->setToolTip(status.isOpen
        ? status.location
        : tr("A workspace provides your responsibilities, courses and plan."));
    m_workspaceDot->setProperty("open", status.isOpen);
    repolish(m_workspaceDot);
}

void MainWindow::refreshAllPages()
{
    for (WorkspacePage *page : m_pages) {
        if (page != nullptr) {
            page->refresh();
        }
    }
}

void MainWindow::checkReminders()
{
    if (!m_facade->status().isOpen) {
        return;
    }
    const QDateTime now = QDateTime::currentDateTime();
    QuietHours quiet;
    const QPair<QTime, QTime> storedQuiet = m_facade->quietHours();
    quiet.start = storedQuiet.first;
    quiet.end = storedQuiet.second;

    QSet<QString> muted;
    std::map<std::string, QString> titles;
    for (const ResponsibilitySummary &responsibility : m_facade->responsibilities()) {
        if (!m_facade->responsibilityRemindersEnabled(responsibility.id)) {
            muted.insert(responsibility.id);
        }
        titles[responsibility.id.toStdString()] = responsibility.title;
    }

    const QList<ReminderView> stored =
        m_facade->reminders(now.date().addDays(-1), now.date().addDays(7));
    const QList<DueReminder> due =
        ReminderEngine::due(stored, now, quiet, muted, m_remindedEntries);
    for (const DueReminder &reminder : due) {
        const QString key = reminder.id + QLatin1Char('|') + reminder.remindAt.toString(Qt::ISODate);
        m_remindedEntries.insert(key);
        if (m_tray == nullptr) {
            continue;
        }
        const auto title = titles.find(reminder.responsibilityId.toStdString());
        m_tray->showMessage(
            tr("Reminder"),
            tr("%1 at %2").arg(title == titles.end() ? tr("Calendar event") : title->second,
                               QLocale().toString(reminder.remindAt, QLocale::ShortFormat)),
            QSystemTrayIcon::Information,
            10000);
    }
    // Keys are pruned only to bound memory; a missed reminder is not repeated.
    if (m_remindedEntries.size() > 500) {
        m_remindedEntries.clear();
    }

    // Follow-ups are delivered from their stored state, so a restart recovers
    // exactly what the user had not yet acknowledged or dismissed.
    for (const FollowUpView &followUp : m_facade->openFollowUps()) {
        if (!followUp.dueAt.isValid() || followUp.dueAt > now
            || followUp.state == QLatin1String("acknowledged")) {
            continue;
        }
        if (quiet.contains(now.time())) {
            continue;
        }
        const QString key = followUp.id + QLatin1Char('|') + followUp.dueAt.toString(Qt::ISODate);
        if (m_remindedFollowUps.contains(key)) {
            continue;
        }
        m_remindedFollowUps.insert(key);
        if (m_tray != nullptr) {
            m_tray->showMessage(
                tr("Follow-up"),
                tr("%1 due %2").arg(followUp.title,
                                    QLocale().toString(followUp.dueAt, QLocale::ShortFormat)),
                QSystemTrayIcon::Information,
                10000);
        }
    }
    if (m_remindedFollowUps.size() > 500) {
        m_remindedFollowUps.clear();
    }
}

void MainWindow::openWorkspaceDialog()
{
    const QString suggestion =
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QStringLiteral("/Equilorien.db");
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
    m_settings.setDatabaseLocation(path);
    refreshWorkspaceStatus();
    refreshAllPages();
}

void MainWindow::quitCompletely()
{
    m_forceQuit = true;
    if (m_tray != nullptr) {
        m_tray->hide();
    }
    qApp->quit();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (!m_forceQuit && m_tray != nullptr && m_settings.closeToTray()) {
        hide();
        event->ignore();
        return;
    }
    QMainWindow::closeEvent(event);
}

} // namespace equilorien::desktop
