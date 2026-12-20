#pragma once

#include <QDialog>
#include <QString>

namespace equilorien::desktop {

// The five choices offered by PLAN section 101.
enum class FirstLaunchAction {
    None,
    CreateDatabase,
    OpenDatabase,
    OpenReadOnly,
    ImportExternalData,
    ExploreDemonstration
};

struct FirstLaunchSelection {
    FirstLaunchAction action = FirstLaunchAction::None;
    QString databasePath;
    QString importPath;
};

enum class FirstLaunchOperation {
    None,
    OpenOrCreate,
    Open,
    OpenReadOnly,
    Import,
    Demonstration
};

struct FirstLaunchPlan {
    FirstLaunchOperation operation = FirstLaunchOperation::None;
    QString databasePath;
    QString importPath;
    bool rememberDatabaseLocation = false;
    // Non-empty when the choice cannot be carried out. The caller shows it
    // instead of silently doing something else.
    QString error;
};

// Pure decision: what a chosen first-launch option actually does.
FirstLaunchPlan planFirstLaunch(const FirstLaunchSelection& selection, bool databaseExists);

// One-time wizard. It only collects a choice; the caller performs the
// operation and remembers it.
class FirstLaunchDialog : public QDialog {
    Q_OBJECT
public:
    explicit FirstLaunchDialog(const QString& suggestedPath, QWidget* parent = nullptr);

    [[nodiscard]] FirstLaunchSelection selection() const { return m_selection; }

private:
    void chooseDatabase(FirstLaunchAction action, bool readOnly);
    void chooseImport();
    void chooseDemonstration();

    QString m_suggestedPath;
    FirstLaunchSelection m_selection;
};

} // namespace equilorien::desktop
