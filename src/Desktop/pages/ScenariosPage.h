#pragma once

#include "widgets/CommonWidgets.h"

class QLabel;
class QListWidget;
class QPushButton;

namespace equilorien::desktop {

class DataTable;

class ScenariosPage : public WorkspacePage {
    Q_OBJECT
public:
    explicit ScenariosPage(WorkspaceFacade *facade, QWidget *parent = nullptr);

    void refresh() override;

private:
    void updateActions();
    void updateComparison();
    void notifyNotConnected(const QString &action);

    QListWidget *m_list = nullptr;
    EmptyState *m_listEmpty = nullptr;
    QLabel *m_baselineLabel = nullptr;
    QLabel *m_scenarioLabel = nullptr;
    QLabel *m_comparisonNote = nullptr;
    DataTable *m_comparison = nullptr;
    QPushButton *m_create = nullptr;
    QPushButton *m_duplicate = nullptr;
    QPushButton *m_rename = nullptr;
    QPushButton *m_compare = nullptr;
    QPushButton *m_apply = nullptr;
    QPushButton *m_discard = nullptr;
};

} // namespace equilorien::desktop
