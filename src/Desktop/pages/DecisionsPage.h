#pragma once

#include "widgets/CommonWidgets.h"

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;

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
    void reloadModels();
    void loadSelectedModel();
    void updateCurve();
    // Confidence dimensions and the three explanation levels for the selected
    // recommendation.
    void updateDecisionAnalysis();
    void showExplanationLevel();
    void saveModel();
    void removeModel();
    void startNewModel();
    QString selectedModelId() const;
    QString currentFormula() const;

    DataTable *m_comparison = nullptr;
    DataTable *m_alternatives = nullptr;
    DataTable *m_opportunity = nullptr;
    CurveChart *m_curve = nullptr;
    QLabel *m_sensitivity = nullptr;
    QLabel *m_curveBasis = nullptr;
    QListWidget *m_missing = nullptr;
    DataTable *m_confidence = nullptr;
    DataTable *m_constraints = nullptr;
    DataTable *m_recovery = nullptr;
    QComboBox *m_explanationLevel = nullptr;
    QPlainTextEdit *m_explanation = nullptr;
    ExplanationView m_explanationCache;

    QComboBox *m_modelSelect = nullptr;
    QComboBox *m_responsibilitySelect = nullptr;
    QLineEdit *m_modelName = nullptr;
    QDoubleSpinBox *m_pointsPerHour = nullptr;
    QDoubleSpinBox *m_kneeHours = nullptr;
    QDoubleSpinBox *m_diminishingFactor = nullptr;
    QDoubleSpinBox *m_maximumImprovement = nullptr;
    QPushButton *m_newModel = nullptr;
    QPushButton *m_saveModel = nullptr;
    QPushButton *m_deleteModel = nullptr;
};

} // namespace equilorien::desktop
