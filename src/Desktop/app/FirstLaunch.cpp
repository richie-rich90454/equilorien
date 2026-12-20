#include "app/FirstLaunch.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QObject>
#include <QPushButton>
#include <QVBoxLayout>

namespace equilorien::desktop {

FirstLaunchPlan planFirstLaunch(const FirstLaunchSelection& selection, bool databaseExists)
{
    FirstLaunchPlan plan;
    plan.databasePath = selection.databasePath;
    plan.importPath = selection.importPath;

    switch (selection.action) {
    case FirstLaunchAction::None:
        return plan;
    case FirstLaunchAction::CreateDatabase:
        if (databaseExists) {
            plan.error = QObject::tr("A database already exists at that location. Open it instead.");
            return plan;
        }
        plan.operation = FirstLaunchOperation::OpenOrCreate;
        plan.rememberDatabaseLocation = true;
        break;
    case FirstLaunchAction::OpenDatabase:
        if (!databaseExists) {
            plan.error = QObject::tr("No database exists at that location.");
            return plan;
        }
        plan.operation = FirstLaunchOperation::Open;
        plan.rememberDatabaseLocation = true;
        break;
    case FirstLaunchAction::OpenReadOnly:
        if (!databaseExists) {
            plan.error = QObject::tr("No database exists at that location.");
            return plan;
        }
        plan.operation = FirstLaunchOperation::OpenReadOnly;
        plan.rememberDatabaseLocation = true;
        break;
    case FirstLaunchAction::ImportExternalData:
        if (!databaseExists) {
            plan.error = QObject::tr("Importing needs an existing workspace database.");
            return plan;
        }
        if (selection.importPath.isEmpty()) {
            plan.error = QObject::tr("Choose the file to import.");
            return plan;
        }
        plan.operation = FirstLaunchOperation::Import;
        plan.rememberDatabaseLocation = true;
        break;
    case FirstLaunchAction::ExploreDemonstration:
        plan.operation = FirstLaunchOperation::Demonstration;
        plan.rememberDatabaseLocation = true;
        break;
    }

    if (plan.operation != FirstLaunchOperation::None && plan.databasePath.isEmpty()) {
        plan.operation = FirstLaunchOperation::None;
        plan.error = QObject::tr("Choose a database location first.");
    }
    return plan;
}

FirstLaunchDialog::FirstLaunchDialog(const QString& suggestedPath, QWidget* parent)
    : QDialog(parent), m_suggestedPath(suggestedPath)
{
    setWindowTitle(tr("Welcome to Equilorien"));
    auto* layout = new QVBoxLayout(this);
    auto* introduction = new QLabel(
        tr("Equilorien keeps everything in a local database file. Choose how to begin; "
           "you can change this later."),
        this);
    introduction->setWordWrap(true);
    layout->addWidget(introduction);

    auto* create = new QPushButton(tr("Create a new database"), this);
    auto* open = new QPushButton(tr("Open an existing database"), this);
    auto* readOnly = new QPushButton(tr("Open a database read-only"), this);
    auto* import = new QPushButton(tr("Import external data (ICS/CSV)"), this);
    auto* demonstration = new QPushButton(tr("Explore a demonstration workspace"), this);
    auto* later = new QPushButton(tr("Not now"), this);

    layout->addWidget(create);
    layout->addWidget(open);
    layout->addWidget(readOnly);
    layout->addWidget(import);
    layout->addWidget(demonstration);
    layout->addWidget(later);

    connect(create, &QPushButton::clicked, this, [this] { chooseDatabase(FirstLaunchAction::CreateDatabase, false); });
    connect(open, &QPushButton::clicked, this, [this] { chooseDatabase(FirstLaunchAction::OpenDatabase, false); });
    connect(readOnly, &QPushButton::clicked, this, [this] { chooseDatabase(FirstLaunchAction::OpenReadOnly, true); });
    connect(import, &QPushButton::clicked, this, [this] { chooseImport(); });
    connect(demonstration, &QPushButton::clicked, this, [this] { chooseDemonstration(); });
    connect(later, &QPushButton::clicked, this, &QDialog::reject);
}

void FirstLaunchDialog::chooseDatabase(FirstLaunchAction action, bool readOnly)
{
    const QString path = readOnly || action == FirstLaunchAction::OpenDatabase
        ? QFileDialog::getOpenFileName(
              this, tr("Open an Equilorien workspace"), m_suggestedPath,
              tr("Equilorien databases (*.db);;All files (*)"))
        : QFileDialog::getSaveFileName(
              this, tr("Create an Equilorien workspace"), m_suggestedPath,
              tr("Equilorien databases (*.db);;All files (*)"));
    if (path.isEmpty()) {
        return;
    }
    m_selection.action = action;
    m_selection.databasePath = path;
    m_selection.importPath.clear();
    accept();
}

void FirstLaunchDialog::chooseImport()
{
    const QString databasePath = QFileDialog::getOpenFileName(
        this, tr("Open the Equilorien workspace to import into"), m_suggestedPath,
        tr("Equilorien databases (*.db);;All files (*)"));
    if (databasePath.isEmpty()) {
        return;
    }
    const QString importPath = QFileDialog::getOpenFileName(
        this, tr("Choose calendar or table data to import"), QString(),
        tr("Calendar and table files (*.ics *.csv);;All files (*)"));
    if (importPath.isEmpty()) {
        return;
    }
    m_selection.action = FirstLaunchAction::ImportExternalData;
    m_selection.databasePath = databasePath;
    m_selection.importPath = importPath;
    accept();
}

void FirstLaunchDialog::chooseDemonstration()
{
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Where should the demonstration workspace live?"), m_suggestedPath,
        tr("Equilorien databases (*.db);;All files (*)"));
    if (path.isEmpty()) {
        return;
    }
    m_selection.action = FirstLaunchAction::ExploreDemonstration;
    m_selection.databasePath = path;
    m_selection.importPath.clear();
    accept();
}

} // namespace equilorien::desktop
