#include "pages/DecisionsPage.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMap>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStandardItem>
#include <QVBoxLayout>

#include <algorithm>
#include <optional>

#include "Decisions/DecisionEngine.h"
#include "Decisions/OpportunityCost.h"
#include "widgets/CurveChart.h"

namespace equilorien::desktop {
namespace {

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

QLabel *note(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("pageSubtitle"));
    label->setWordWrap(true);
    return label;
}

QDoubleSpinBox *numberField(QWidget *parent, double maximum, int decimals, double step)
{
    auto *field = new QDoubleSpinBox(parent);
    field->setRange(0.0, maximum);
    field->setDecimals(decimals);
    field->setSingleStep(step);
    field->setKeyboardTracking(false);
    return field;
}

} // namespace

DecisionsPage::DecisionsPage(WorkspaceFacade *facade, QWidget *parent)
    : WorkspacePage(facade, parent)
{
    setObjectName(QStringLiteral("pageContent"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(14);

    layout->addWidget(new PageHeader(tr("Decisions"),
                                     tr("Compare responsibilities and see what each extra unit of effort buys."), this));
    layout->addWidget(new Banner(
        tr("Factual values come from recorded data. Curves, sensitivity and confidence are model-based estimates and say so."),
        Banner::Tone::Info, this));

    auto *comparisonCard = new SectionCard(tr("Comparison"), this);
    m_comparison = new DataTable({tr("Responsibility"), tr("Urgency"), tr("Importance"), tr("Due"), tr("Basis")},
                                 tr("No responsibilities to compare. Open a workspace to load them."), comparisonCard);
    comparisonCard->contentLayout()->addWidget(m_comparison);
    layout->addWidget(comparisonCard, 1);

    auto *lower = new QHBoxLayout;
    lower->setSpacing(12);

    auto *curveCard = new SectionCard(tr("Marginal benefit"), this);
    curveCard->setSubtitle(tr("Model-based estimate from a stored benefit model. The benefit of the next unit of effort."));

    auto *modelRow = new QHBoxLayout;
    modelRow->setSpacing(8);
    m_modelSelect = new QComboBox(curveCard);
    m_modelSelect->setAccessibleName(tr("Stored benefit model"));
    m_newModel = new QPushButton(tr("New"), curveCard);
    m_saveModel = new QPushButton(tr("Save"), curveCard);
    m_saveModel->setProperty("primary", true);
    m_deleteModel = new QPushButton(tr("Delete"), curveCard);
    modelRow->addWidget(m_modelSelect, 1);
    modelRow->addWidget(m_newModel);
    modelRow->addWidget(m_saveModel);
    modelRow->addWidget(m_deleteModel);
    curveCard->contentLayout()->addLayout(modelRow);

    m_modelName = new QLineEdit(curveCard);
    m_modelName->setPlaceholderText(tr("Model name"));
    m_modelName->setAccessibleName(tr("Benefit model name"));
    curveCard->contentLayout()->addWidget(m_modelName);

    auto *parameters = new QHBoxLayout;
    parameters->setSpacing(8);
    const auto addField = [&](const QString &label, QDoubleSpinBox *field) {
        auto *column = new QVBoxLayout;
        auto *caption = new QLabel(label, curveCard);
        caption->setObjectName(QStringLiteral("pageSubtitle"));
        column->addWidget(caption);
        column->addWidget(field);
        parameters->addLayout(column);
    };
    m_pointsPerHour = numberField(curveCard, 1000.0, 2, 1.0);
    m_pointsPerHour->setAccessibleName(tr("Points per hour"));
    m_kneeHours = numberField(curveCard, 100.0, 2, 0.5);
    m_kneeHours->setAccessibleName(tr("Hours before diminishing returns"));
    m_diminishingFactor = numberField(curveCard, 10.0, 2, 0.1);
    m_diminishingFactor->setAccessibleName(tr("Diminishing factor"));
    m_maximumImprovement = numberField(curveCard, 1000.0, 2, 5.0);
    m_maximumImprovement->setAccessibleName(tr("Maximum improvement"));
    addField(tr("Points per hour"), m_pointsPerHour);
    addField(tr("Linear until (hours)"), m_kneeHours);
    addField(tr("Diminishing factor"), m_diminishingFactor);
    addField(tr("Maximum improvement"), m_maximumImprovement);
    curveCard->contentLayout()->addLayout(parameters);

    auto *responsibilityRow = new QHBoxLayout;
    responsibilityRow->setSpacing(8);
    m_responsibilitySelect = new QComboBox(curveCard);
    m_responsibilitySelect->setAccessibleName(tr("Responsibility to evaluate"));
    responsibilityRow->addWidget(new QLabel(tr("Responsibility"), curveCard));
    responsibilityRow->addWidget(m_responsibilitySelect, 1);
    curveCard->contentLayout()->addLayout(responsibilityRow);

    m_curve = new CurveChart(curveCard);
    m_curve->setAxisTitles(tr("Effort (minutes)"), tr("Marginal benefit"));
    m_curve->setSeriesLabel(tr("Model-based estimate"));
    m_curve->setEmptyMessage(tr("No benefit model is stored in this workspace, so a marginal-benefit curve cannot be computed."));
    curveCard->contentLayout()->addWidget(m_curve, 1);
    m_curveBasis = note(QString(), curveCard);
    curveCard->contentLayout()->addWidget(m_curveBasis);
    lower->addWidget(curveCard, 2);

    auto *rightColumn = new QVBoxLayout;
    rightColumn->setSpacing(12);

    auto *alternativesCard = new SectionCard(tr("Alternatives"), this);
    m_alternatives = new DataTable({tr("Run and alternative"), tr("Score"), tr("Rank"), tr("Rationale")},
                                   tr("No alternatives yet."), alternativesCard);
    alternativesCard->contentLayout()->addWidget(m_alternatives);
    rightColumn->addWidget(alternativesCard);

    auto *opportunityCard = new SectionCard(tr("Opportunity cost"), this);
    opportunityCard->setSubtitle(tr("Computed by the Decisions opportunity-cost engine from scored alternatives. It is only as meaningful as the stored scores."));
    m_opportunity = new DataTable({tr("Alternative"), tr("Displaced plan"), tr("Opportunity cost")},
                                  tr("No scored alternatives to analyze."), opportunityCard);
    opportunityCard->contentLayout()->addWidget(m_opportunity);
    rightColumn->addWidget(opportunityCard);

    auto *sensitivityCard = new SectionCard(tr("Sensitivity notes"), this);
    m_sensitivity = note(tr("Open a workspace to analyze sensitivity."), sensitivityCard);
    sensitivityCard->contentLayout()->addWidget(m_sensitivity);
    rightColumn->addWidget(sensitivityCard);

    auto *missingCard = new SectionCard(tr("Missing information"), this);
    m_missing = new QListWidget(missingCard);
    m_missing->setSelectionMode(QAbstractItemView::NoSelection);
    m_missing->setFocusPolicy(Qt::NoFocus);
    m_missing->setMaximumHeight(120);
    missingCard->contentLayout()->addWidget(m_missing);
    rightColumn->addWidget(missingCard);

    auto *confidenceCard = new SectionCard(tr("Confidence"), this);
    confidenceCard->setSubtitle(tr("Six independent dimensions. There is deliberately no aggregate percentage."));
    m_confidence = new DataTable({tr("Dimension"), tr("Level"), tr("Detail")},
                                 tr("Select a responsibility and a benefit model to build a confidence report."),
                                 confidenceCard);
    confidenceCard->contentLayout()->addWidget(m_confidence);
    rightColumn->addWidget(confidenceCard);

    auto *constraintsCard = new SectionCard(tr("Constraints"), this);
    m_constraints = new DataTable({tr("Constraint"), tr("State"), tr("Detail")},
                                  tr("Select a responsibility to see the constraints of its recommendation."),
                                  constraintsCard);
    constraintsCard->contentLayout()->addWidget(m_constraints);
    rightColumn->addWidget(constraintsCard);

    auto *recoveryCard = new SectionCard(tr("Recovery opportunities"), this);
    recoveryCard->setSubtitle(tr("Recovery is defined per course; only stored policies are listed."));
    m_recovery = new DataTable({tr("Course"), tr("Policy"), tr("Maximum recovery")},
                               tr("No recovery policy is stored in this workspace."), recoveryCard);
    recoveryCard->contentLayout()->addWidget(m_recovery);
    rightColumn->addWidget(recoveryCard);

    auto *explanationCard = new SectionCard(tr("Explanation"), this);
    auto *levelRow = new QHBoxLayout;
    levelRow->addWidget(new QLabel(tr("Level"), explanationCard));
    m_explanationLevel = new QComboBox(explanationCard);
    m_explanationLevel->addItem(tr("Concise"), QStringLiteral("concise"));
    m_explanationLevel->addItem(tr("Detailed"), QStringLiteral("detailed"));
    m_explanationLevel->addItem(tr("Mathematical"), QStringLiteral("mathematical"));
    levelRow->addWidget(m_explanationLevel, 1);
    explanationCard->contentLayout()->addLayout(levelRow);
    m_explanation = new QPlainTextEdit(explanationCard);
    m_explanation->setReadOnly(true);
    m_explanation->setMinimumHeight(120);
    m_explanation->setPlaceholderText(tr("Select a responsibility to explain the recommendation."));
    explanationCard->contentLayout()->addWidget(m_explanation);
    rightColumn->addWidget(explanationCard);

    lower->addLayout(rightColumn, 1);
    layout->addLayout(lower, 1);

    connect(m_modelSelect, &QComboBox::currentIndexChanged, this, [this](int) {
        loadSelectedModel();
        updateCurve();
    });
    connect(m_responsibilitySelect, &QComboBox::currentIndexChanged, this, [this](int) { updateCurve(); });
    for (QDoubleSpinBox *field : {m_pointsPerHour, m_kneeHours, m_diminishingFactor, m_maximumImprovement}) {
        connect(field, &QDoubleSpinBox::valueChanged, this, [this](double) { updateCurve(); });
    }
    connect(m_explanationLevel, &QComboBox::currentIndexChanged, this, [this](int) { showExplanationLevel(); });
    connect(m_newModel, &QPushButton::clicked, this, &DecisionsPage::startNewModel);
    connect(m_saveModel, &QPushButton::clicked, this, &DecisionsPage::saveModel);
    connect(m_deleteModel, &QPushButton::clicked, this, &DecisionsPage::removeModel);

    refresh();
}

void DecisionsPage::refresh()
{
    m_comparison->clear();
    for (const ResponsibilitySummary &item : m_facade->responsibilities()) {
        appendRow(m_comparison, {item.title,
                                 item.urgency > 0.0 ? QString::number(item.urgency, 'f', 0) : notAvailable(),
                                 item.importance > 0.0 ? QString::number(item.importance, 'f', 0) : notAvailable(),
                                 item.dueDate.isValid() ? formatDate(item.dueDate) : notAvailable(),
                                 tr("Recorded")});
    }

    m_alternatives->clear();
    for (const DecisionAlternativeView &alternative : m_facade->decisionAlternatives()) {
        appendRow(m_alternatives,
                  {tr("%1: %2").arg(alternative.runId.left(8), alternative.label),
                   alternative.hasScore ? QString::number(alternative.score, 'f', 3) : notAvailable(),
                   alternative.hasRank ? QString::number(alternative.rank) : notAvailable(),
                   alternative.rationale.isEmpty() ? notAvailable() : alternative.rationale});
    }

    {
        const QSignalBlocker blocker(m_responsibilitySelect);
        const QString current = m_responsibilitySelect->currentData().toString();
        m_responsibilitySelect->clear();
        for (const ResponsibilitySummary &item : m_facade->responsibilities()) {
            m_responsibilitySelect->addItem(item.title, item.id);
        }
        const int index = m_responsibilitySelect->findData(current);
        if (index >= 0) {
            m_responsibilitySelect->setCurrentIndex(index);
        } else if (m_responsibilitySelect->count() > 0) {
            m_responsibilitySelect->setCurrentIndex(0);
        }
    }

    reloadModels();
    updateOpportunityCost();
    updateNotes();

    m_recovery->clear();
    for (const RecoveryPolicyView &policy : m_facade->recoveryPolicies()) {
        appendRow(m_recovery, {policy.courseLabel,
                               policy.description.isEmpty()
                                   ? policy.name
                                   : tr("%1 - %2").arg(policy.name, policy.description),
                               QStringLiteral("%1%").arg(policy.maxRecoveryFraction * 100.0, 0, 'f', 0)});
    }
}

QString DecisionsPage::selectedModelId() const
{
    return m_modelSelect->currentData().toString();
}

QString DecisionsPage::currentFormula() const
{
    QJsonObject object;
    object.insert(QStringLiteral("kind"), QStringLiteral("preparation"));
    object.insert(QStringLiteral("pointsPerHour"), m_pointsPerHour->value());
    object.insert(QStringLiteral("diminishingAfterHours"), m_kneeHours->value());
    object.insert(QStringLiteral("diminishingFactor"), m_diminishingFactor->value());
    object.insert(QStringLiteral("maximumImprovement"), m_maximumImprovement->value());
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}

void DecisionsPage::reloadModels()
{
    const QString current = selectedModelId();
    {
        const QSignalBlocker blocker(m_modelSelect);
        m_modelSelect->clear();
        for (const BenefitModelView &model : m_facade->benefitModels()) {
            m_modelSelect->addItem(model.name, model.id);
        }
        const int index = m_modelSelect->findData(current);
        if (index >= 0) {
            m_modelSelect->setCurrentIndex(index);
        } else if (m_modelSelect->count() > 0) {
            m_modelSelect->setCurrentIndex(0);
        }
    }
    loadSelectedModel();
    updateCurve();
}

void DecisionsPage::loadSelectedModel()
{
    const QString id = selectedModelId();
    const QList<BenefitModelView> models = m_facade->benefitModels();
    const auto found = std::find_if(models.begin(), models.end(),
                                   [&id](const BenefitModelView &model) { return model.id == id; });
    const QSignalBlocker nameBlocker(m_modelName);
    if (found == models.end()) {
        return;
    }

    m_modelName->setText(found->name);
    const QJsonDocument document = QJsonDocument::fromJson(found->formula.toUtf8());
    if (!document.isObject()) {
        return;
    }
    const QJsonObject object = document.object();
    const decisions::PreparationBenefitModel::Parameters defaults;
    const auto read = [&object](const char *key, double fallback) {
        const QJsonValue value = object.value(QLatin1String(key));
        return value.isDouble() ? value.toDouble() : fallback;
    };
    const QSignalBlocker pointsBlocker(m_pointsPerHour);
    const QSignalBlocker kneeBlocker(m_kneeHours);
    const QSignalBlocker factorBlocker(m_diminishingFactor);
    const QSignalBlocker capBlocker(m_maximumImprovement);
    m_pointsPerHour->setValue(read("pointsPerHour", defaults.pointsPerHour));
    m_kneeHours->setValue(read("diminishingAfterHours", defaults.diminishingAfterHours));
    m_diminishingFactor->setValue(read("diminishingFactor", defaults.diminishingFactor));
    m_maximumImprovement->setValue(read("maximumImprovement", defaults.maximumImprovement));
}

void DecisionsPage::startNewModel()
{
    m_modelSelect->setCurrentIndex(-1);
    m_modelName->clear();
    const decisions::PreparationBenefitModel::Parameters defaults;
    const QSignalBlocker pointsBlocker(m_pointsPerHour);
    const QSignalBlocker kneeBlocker(m_kneeHours);
    const QSignalBlocker factorBlocker(m_diminishingFactor);
    const QSignalBlocker capBlocker(m_maximumImprovement);
    m_pointsPerHour->setValue(defaults.pointsPerHour);
    m_kneeHours->setValue(defaults.diminishingAfterHours);
    m_diminishingFactor->setValue(defaults.diminishingFactor);
    m_maximumImprovement->setValue(defaults.maximumImprovement);
    m_modelName->setFocus();
    updateCurve();
}

void DecisionsPage::saveModel()
{
    const QString error = m_facade->saveBenefitModel(
        selectedModelId(), m_modelName->text(), QString(), currentFormula());
    if (!error.isEmpty()) {
        m_curveBasis->setText(error);
        return;
    }
    refresh();
    m_curveBasis->setText(tr("Benefit model saved."));
}

void DecisionsPage::removeModel()
{
    const QString id = selectedModelId();
    if (id.isEmpty()) {
        return;
    }
    if (QMessageBox::question(this, tr("Delete benefit model"),
                              tr("Delete the selected benefit model? Stored curves can no longer be computed from it."))
        != QMessageBox::Yes) {
        return;
    }
    const QString error = m_facade->removeBenefitModel(id);
    if (!error.isEmpty()) {
        m_curveBasis->setText(error);
        return;
    }
    refresh();
}

void DecisionsPage::updateCurve()
{
    updateDecisionAnalysis();
    m_curve->clear();
    const QString modelId = selectedModelId();
    const QString responsibilityId = m_responsibilitySelect->currentData().toString();
    if (modelId.isEmpty()) {
        m_curve->setEmptyMessage(tr("No benefit model is stored or selected. Create one to compute a curve."));
        m_curveBasis->setText(tr("A curve needs a stored model and a responsibility with a recorded effort estimate."));
        m_deleteModel->setEnabled(false);
        return;
    }
    m_deleteModel->setEnabled(true);
    if (responsibilityId.isEmpty()) {
        m_curve->setEmptyMessage(tr("Select a responsibility with a recorded effort estimate."));
        m_curveBasis->setText(QString());
        return;
    }

    const MarginalBenefitCurve curve = m_facade->marginalBenefitCurve(modelId, responsibilityId, 15);
    m_curveBasis->setText(curve.basis);
    if (!curve.available) {
        m_curve->setEmptyMessage(curve.basis.isEmpty()
            ? tr("The stored model produced no curve for this responsibility.")
            : curve.basis);
        return;
    }

    QVector<QPointF> points;
    for (const MarginalBenefitPoint &point : curve.points) {
        if (point.available) {
            points.append(QPointF(point.minutes, point.marginalPerMinute));
        }
    }
    m_curve->setAxisTitles(tr("Effort (minutes)"),
                           curve.unit.isEmpty() ? tr("Marginal benefit") : curve.unit);
    m_curve->setPoints(points);
}

void DecisionsPage::updateDecisionAnalysis()
{
    const QString responsibilityId = m_responsibilitySelect->currentData().toString();
    const QString modelId = selectedModelId();
    m_confidence->clear();
    const ConfidenceReportView report = m_facade->decisionConfidence(responsibilityId, modelId);
    if (!report.available) {
        m_confidence->setEmptyMessage(tr("Select a responsibility and a benefit model to build a confidence report."));
    } else {
        for (const ConfidenceDimensionView &dimension : report.dimensions) {
            appendRow(m_confidence, {dimension.label, dimension.level, dimension.detail});
        }
    }
    m_explanationCache = m_facade->decisionExplanation(responsibilityId, modelId);
    m_constraints->clear();
    for (const ExplanationConstraintView &constraint : m_explanationCache.constraints) {
        appendRow(m_constraints,
                  {constraint.name, constraint.satisfied ? tr("Satisfied") : tr("Not satisfied"),
                   constraint.detail});
    }
    showExplanationLevel();
}

void DecisionsPage::showExplanationLevel()
{
    if (!m_explanationCache.available) {
        m_explanation->clear();
        return;
    }
    const QString level = m_explanationLevel->currentData().toString();
    m_explanation->setPlainText(level == QLatin1String("detailed")        ? m_explanationCache.detailed
                                : level == QLatin1String("mathematical") ? m_explanationCache.mathematical
                                                                        : m_explanationCache.concise);
}

void DecisionsPage::updateOpportunityCost()
{
    m_opportunity->clear();
    std::vector<decisions::CandidatePlan> candidates;
    QMap<QString, DecisionAlternativeView> byId;
    for (const DecisionAlternativeView &alternative : m_facade->decisionAlternatives()) {
        if (!alternative.hasScore) {
            continue;
        }
        const QString key = alternative.runId + QLatin1Char(':') + alternative.optionId;
        decisions::CandidatePlan candidate;
        candidate.id = key.toStdString();
        candidate.value = alternative.score;
        candidate.availability = core::Availability::Known;
        candidates.push_back(std::move(candidate));
        byId.insert(key, alternative);
    }
    if (candidates.empty()) {
        return;
    }

    // The best feasible plan here is the single highest-scored alternative.
    // This is an exact best response over the supplied candidates, not a claim
    // that a full planner was run.
    const auto evaluator = [](const std::vector<decisions::CandidatePlan> &available)
        -> std::optional<decisions::PlanEvaluation> {
        if (available.empty()) {
            return std::nullopt;
        }
        const auto best = std::max_element(
            available.begin(), available.end(),
            [](const decisions::CandidatePlan &a, const decisions::CandidatePlan &b) {
                return a.value < b.value;
            });
        decisions::PlanEvaluation evaluation;
        evaluation.value = best->value;
        evaluation.selectedIds = {best->id};
        evaluation.status = core::SolverStatus::ProvenOptimal;
        evaluation.basis = "best single scored alternative";
        return evaluation;
    };

    const decisions::OpportunityCostReport report =
        decisions::computeOpportunityCosts(candidates, evaluator);
    for (const decisions::OpportunityCostEntry &entry : report.entries) {
        const DecisionAlternativeView alternative = byId.value(QString::fromStdString(entry.candidateId));
        appendRow(m_opportunity,
                  {alternative.label,
                   entry.displacedPlan ? QString::number(entry.displacedPlan->value, 'f', 3) : notAvailable(),
                   entry.opportunityCost ? QString::number(*entry.opportunityCost, 'f', 3) : notAvailable()});
    }
}

void DecisionsPage::updateNotes()
{
    const WorkspaceStatus status = m_facade->status();
    const QList<ResponsibilitySummary> responsibilities = m_facade->responsibilities();
    const QList<DecisionSummary> decisions = m_facade->decisions();
    const QList<BenefitModelView> models = m_facade->benefitModels();

    m_missing->clear();
    if (!status.isOpen) {
        m_missing->addItem(tr("No workspace is open."));
        m_sensitivity->setText(tr("Open a workspace to analyze sensitivity."));
    } else {
        if (responsibilities.isEmpty()) {
            m_missing->addItem(tr("No responsibilities to compare."));
        }
        if (decisions.isEmpty()) {
            m_missing->addItem(tr("No saved decision alternatives."));
        }
        if (models.isEmpty()) {
            m_missing->addItem(tr("No benefit model is stored, so marginal benefit cannot be estimated."));
        }
        if (m_responsibilitySelect->currentData().toString().isEmpty()) {
            m_missing->addItem(tr("No responsibility with a recorded effort estimate is selected."));
        }
        m_missing->addItem(tr("No cost estimates or preference weights are stored for these alternatives."));
        m_sensitivity->setText(models.isEmpty()
            ? tr("Sensitivity is limited to the recorded scores; no benefit model or preference weights are stored.")
            : tr("The curve is a model-based estimate from the stored benefit model; recorded scores in the alternatives table are factual."));
    }
}

} // namespace equilorien::desktop
