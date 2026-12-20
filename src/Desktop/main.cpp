#include <QApplication>
#include <QDir>
#include <QFont>
#include <QFontDatabase>
#include <QSettings>
#include <QStyleFactory>

#include <memory>
#include <string>

#include "app/AppSettings.h"
#include "app/FirstLaunch.h"
#include "app/MainWindow.h"
#include "core/NullWorkspaceFacade.h"

#ifdef EQUILORIEN_HAS_BACKEND
#include "Core/Log.h"
#include "core/ApplicationWorkspaceFacade.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QStandardPaths>
#endif

#ifdef EQUILORIEN_HAS_PLATFORM
#include "Platform/LogSink.h"
#include "Platform/PortableMode.h"
#endif

namespace {

// Portable mode keeps settings beside the application. When that location is
// read-only nothing is redirected silently: the user chooses, or is told.
void configurePortableSettings()
{
#ifdef EQUILORIEN_HAS_PLATFORM
    const std::string executableDirectory = QCoreApplication::applicationDirPath().toStdString();
    if (!equilorien::platform::hasPortableFlag(executableDirectory)) {
        return;
    }
    const std::string dataDirectory = executableDirectory + "/Data";
    if (equilorien::platform::directoryIsWritable(dataDirectory)) {
        const auto layout = equilorien::platform::resolvePortableLayout(dataDirectory);
        if (layout) {
            QSettings::setDefaultFormat(QSettings::IniFormat);
            QSettings::setPath(
                QSettings::IniFormat,
                QSettings::UserScope,
                QString::fromStdString(layout.value().settingsDirectory));
        }
        return;
    }

    const auto answer = QMessageBox::question(
        nullptr,
        QObject::tr("Portable mode"),
        QObject::tr("The application folder is read-only, so settings cannot be stored there.\n"
                    "Do you want to choose a writable settings directory?"));
    if (answer == QMessageBox::Yes) {
        const QString chosen = QFileDialog::getExistingDirectory(
            nullptr, QObject::tr("Choose a settings directory"), QDir::homePath());
        if (!chosen.isEmpty()) {
            QSettings::setDefaultFormat(QSettings::IniFormat);
            QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, chosen);
            return;
        }
        QMessageBox::information(
            nullptr,
            QObject::tr("Portable mode"),
            QObject::tr("No directory selected. Settings use the standard user configuration for this run."));
    }
#endif
}

} // namespace

int main(int argc, char *argv[])
{
    QApplication application(argc, argv);
    QApplication::setApplicationName(QStringLiteral("Equilorien"));
    QApplication::setApplicationDisplayName(QStringLiteral("Equilorien"));
    QApplication::setOrganizationName(QStringLiteral("Equilorien"));
    QApplication::setApplicationVersion(QStringLiteral("0.1.0"));

    configurePortableSettings();

    // Fusion keeps the palette and spacing consistent across platforms; the
    // stylesheet in ThemeManager supplies the Equilorien visual language.
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    QFont font = application.font();
    if (QFontDatabase::families().contains(QStringLiteral("Noto Sans"))) {
        font.setFamily(QStringLiteral("Noto Sans"));
    }
    font.setStyleHint(QFont::SansSerif);
    application.setFont(font);

    equilorien::desktop::AppSettings settings;
    std::unique_ptr<equilorien::desktop::WorkspaceFacade> facade;
    const QStringList arguments = application.arguments();

#ifdef EQUILORIEN_HAS_BACKEND
    auto backend = std::make_unique<equilorien::desktop::ApplicationWorkspaceFacade>();
    QString databasePath;
    const int flag = arguments.indexOf(QStringLiteral("--database"));
    if (flag >= 0 && flag + 1 < arguments.size()) {
        databasePath = arguments.at(flag + 1);
    }
    if (databasePath.isEmpty()) {
        databasePath = settings.databaseLocation();
    }

#ifdef EQUILORIEN_HAS_PLATFORM
    if (const std::string logPath = equilorien::platform::defaultLogFilePath(); !logPath.empty()) {
        equilorien::core::Log::instance().addSink(
            std::make_unique<equilorien::platform::RotatingFileSink>(logPath));
    }
#endif
    equilorien::core::Log::instance().log(
        equilorien::core::LogLevel::Info, equilorien::core::LogCategory::Application, "application started");

    const QString suggestion =
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QStringLiteral("/Equilorien.db");

    if (databasePath.isEmpty() && !settings.firstLaunchCompleted()) {
        equilorien::desktop::FirstLaunchDialog dialog(suggestion);
        if (dialog.exec() == QDialog::Accepted) {
            const auto selection = dialog.selection();
            const auto plan =
                equilorien::desktop::planFirstLaunch(selection, QFileInfo::exists(selection.databasePath));
            if (!plan.error.isEmpty()) {
                QMessageBox::warning(nullptr, QObject::tr("Workspace"), plan.error);
            } else {
                QString error;
                switch (plan.operation) {
                case equilorien::desktop::FirstLaunchOperation::OpenReadOnly:
                    error = backend->openWorkspaceReadOnly(plan.databasePath);
                    break;
                case equilorien::desktop::FirstLaunchOperation::Import:
                    error = backend->openWorkspace(plan.databasePath);
                    if (error.isEmpty()) {
                        error = backend->importExternalData(plan.importPath);
                    }
                    break;
                case equilorien::desktop::FirstLaunchOperation::Demonstration:
                    error = backend->openOrCreate(plan.databasePath);
                    if (error.isEmpty()) {
                        error = backend->seedDemonstration();
                    }
                    break;
                case equilorien::desktop::FirstLaunchOperation::Open:
                case equilorien::desktop::FirstLaunchOperation::OpenOrCreate:
                case equilorien::desktop::FirstLaunchOperation::None:
                default:
                    error = backend->openOrCreate(plan.databasePath);
                    break;
                }
                if (error.isEmpty()) {
                    databasePath = plan.databasePath;
                    settings.setDatabaseLocation(databasePath);
                    settings.setDatabaseReadOnly(
                        plan.operation == equilorien::desktop::FirstLaunchOperation::OpenReadOnly);
                    settings.setFirstLaunchCompleted(true);
                } else {
                    QMessageBox::warning(nullptr, QObject::tr("Workspace"), error);
                }
            }
        }
    } else if (databasePath.isEmpty() && settings.firstLaunchCompleted()) {
        databasePath = QFileDialog::getSaveFileName(
            nullptr,
            QObject::tr("Open or create an Equilorien workspace"),
            suggestion,
            QObject::tr("Equilorien databases (*.db);;All files (*)"));
        if (!databasePath.isEmpty()) {
            settings.setDatabaseLocation(databasePath);
        }
    }

    if (!databasePath.isEmpty() && !backend->hasWorkspace()) {
        const QString error = settings.databaseReadOnly()
            ? backend->openWorkspaceReadOnly(databasePath)
            : backend->openOrCreate(databasePath);
        if (error.isEmpty()) {
            settings.setDatabaseLocation(databasePath);
        } else {
            QMessageBox::warning(nullptr, QObject::tr("Workspace"), error);
        }
    }
    facade = std::move(backend);
#else
    facade = std::make_unique<equilorien::desktop::NullWorkspaceFacade>();
#endif

    equilorien::desktop::MainWindow window(facade.get());
    window.show();

    // Headless screenshot mode: renders each workspace and exits. Used to
    // produce the committed documentation images.
    const int screenshotFlag = arguments.indexOf(QStringLiteral("--screenshot"));
    if (screenshotFlag >= 0 && screenshotFlag + 1 < arguments.size()) {
        const QString directory = arguments.at(screenshotFlag + 1);
        QDir().mkpath(directory);
        const QStringList names{
            QStringLiteral("today"),
            QStringLiteral("calendar"),
            QStringLiteral("responsibilities"),
            QStringLiteral("decisions"),
            QStringLiteral("academics"),
            QStringLiteral("scenarios"),
            QStringLiteral("coordination"),
            QStringLiteral("insights"),
            QStringLiteral("settings")};
        for (int index = 0; index < window.workspaceCount(); ++index) {
            window.navigateTo(index);
            application.processEvents();
            const QString name = QStringLiteral("%1-%2.png")
                                     .arg(index + 1, 2, 10, QLatin1Char('0'))
                                     .arg(names.value(index, QString::number(index)));
            if (!window.grab().save(directory + QLatin1Char('/') + name)) {
                return 1;
            }
        }
        return 0;
    }

    return application.exec();
}
