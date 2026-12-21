#include "Scenarios/Templates.h"

#include <algorithm>

namespace equilorien::scenarios {

std::vector<ScenarioFieldDefinition> scenarioFieldDefinitions()
{
    return {
        {std::string("responsibility"), std::string("title"), std::string("Title"), ValueKind::String, {}},
        {std::string("responsibility"), std::string("status"), std::string("Status"), ValueKind::String,
         {std::string("inbox"), std::string("active"), std::string("planned"), std::string("in_progress"),
          std::string("paused"), std::string("blocked"), std::string("completed"), std::string("cancelled")}},
        {std::string("responsibility"), std::string("category"), std::string("Category"), ValueKind::String, {}},
        {std::string("responsibility"), std::string("deadline"), std::string("Deadline"), ValueKind::Date, {}},
        {std::string("course"), std::string("title"), std::string("Title"), ValueKind::String, {}},
        {std::string("course"), std::string("status"), std::string("Status"), ValueKind::String,
         {std::string("active"), std::string("completed"), std::string("archived")}},
        {std::string("course"), std::string("credits"), std::string("Credits"), ValueKind::Decimal, {}},
        {std::string("assessment"), std::string("title"), std::string("Title"), ValueKind::String, {}},
        {std::string("assessment"), std::string("status"), std::string("Status"), ValueKind::String,
         {std::string("planned"), std::string("in_progress"), std::string("completed"), std::string("cancelled")}},
        {std::string("assessment"), std::string("weight"), std::string("Course weight (%)"), ValueKind::Decimal, {}},
        {std::string("assessment"), std::string("dueAt"), std::string("Due date"), ValueKind::Date, {}},
        {std::string("assessment"), std::string("preparationMinutes"), std::string("Preparation (min)"),
         ValueKind::Integer, {}},
        {std::string("assessment"), std::string("targetPercentage"), std::string("Target score (%)"),
         ValueKind::Decimal, {}},
    };
}

const ScenarioFieldDefinition* findScenarioField(const std::string& entityKind, const std::string& field)
{
    static const std::vector<ScenarioFieldDefinition> definitions = scenarioFieldDefinitions();
    const auto found = std::find_if(definitions.begin(), definitions.end(),
                                    [&entityKind, &field](const ScenarioFieldDefinition& definition) {
                                        return definition.entityKind == entityKind && definition.field == field;
                                    });
    return found == definitions.end() ? nullptr : &*found;
}

std::vector<ScenarioTemplate> builtInScenarioTemplates()
{
    std::vector<ScenarioTemplate> templates;

    templates.push_back(ScenarioTemplate{
        std::string("assessment-more-preparation"),
        std::string("Give an assessment more preparation"),
        std::string("What if this assessment needs more time than estimated?"),
        {{std::string("assessment"), std::string("preparationMinutes"), std::string("Preparation (min)"),
          ValueKind::Integer, Value::integer(120), {}}}});

    templates.push_back(ScenarioTemplate{
        std::string("assessment-weight"),
        std::string("Change an assessment weight"),
        std::string("What if this assessment counts more or less toward the course grade?"),
        {{std::string("assessment"), std::string("weight"), std::string("Course weight (%)"), ValueKind::Decimal,
          Value::decimal(20.0), {}}}});

    templates.push_back(ScenarioTemplate{
        std::string("assessment-deadline"),
        std::string("Move an assessment deadline"),
        std::string("What if the assessment date changes?"),
        {{std::string("assessment"), std::string("dueAt"), std::string("New due date"), ValueKind::Date,
          Value::date(core::LocalDate{2026, 1, 15}), {}}}});

    templates.push_back(ScenarioTemplate{
        std::string("course-credits"),
        std::string("Change course credit weight"),
        std::string("What if this course counts for more credits?"),
        {{std::string("course"), std::string("credits"), std::string("Credits"), ValueKind::Decimal,
          Value::decimal(4.0), {}}}});

    templates.push_back(ScenarioTemplate{
        std::string("responsibility-protected"),
        std::string("Protect a responsibility"),
        std::string("What if this responsibility gets a hard deadline?"),
        {{std::string("responsibility"), std::string("deadline"), std::string("Deadline"), ValueKind::Date,
          Value::date(core::LocalDate{2026, 1, 10}), {}}}});

    templates.push_back(ScenarioTemplate{
        std::string("responsibility-status"),
        std::string("Change a responsibility status"),
        std::string("What if this responsibility is paused, blocked or completed?"),
        {{std::string("responsibility"), std::string("status"), std::string("Status"), ValueKind::String,
          Value::text("paused"),
          {std::string("inbox"), std::string("active"), std::string("planned"), std::string("in_progress"),
           std::string("paused"), std::string("blocked"), std::string("completed"), std::string("cancelled")}}}});

    return templates;
}

std::vector<ScenarioChange> instantiateScenarioTemplate(
    const ScenarioTemplate& scenarioTemplate, const std::map<std::string, std::string>& entityIds,
    const std::vector<Value>& values, const BaselineSnapshot& baseline)
{
    std::vector<ScenarioChange> changes;
    for (std::size_t index = 0; index < scenarioTemplate.fields.size(); ++index) {
        const ScenarioTemplateField& field = scenarioTemplate.fields[index];
        const auto entity = entityIds.find(field.entityKind);
        if (entity == entityIds.end() || entity->second.empty()) {
            continue;
        }
        EntityRef reference{field.entityKind, entity->second};
        ScenarioChange change;
        change.entity = reference;
        change.field = field.field;
        change.oldValue = baseline.find(reference, field.field).value_or(Value::absent());
        change.newValue = index < values.size() ? values[index] : field.defaultValue;
        changes.push_back(std::move(change));
    }
    return changes;
}

} // namespace equilorien::scenarios
