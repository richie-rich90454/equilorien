#pragma once

#include "widgets/CommonWidgets.h"

class QLabel;
class QListWidget;

namespace equilorien::desktop {

class CurveChart;
class DataTable;

class DecisionsPage : public WorkspacePage {
    Q_OBJECT
public:
    explicit DecisionsPage(WorkspaceFacade *facade, QWidget *parent = nullptr);

    void refresh() override;

private:
    void updateNotes();
    void updateOpportunityCost();

    DataTable *m_comparison = nullptr;
    DataTable *m_alternatives = nullptr;
    DataTable *m_opportunity = nullptr;
    CurveChart *m_curve = nullptr;
    QLabel *m_sensitivity = nullptr;
    QListWidget *m_missing = nullptr;
};

} // namespace equilorien::desktop
