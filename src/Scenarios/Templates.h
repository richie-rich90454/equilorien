#pragma once

#include "Scenarios/Scenario.h"
#include "Scenarios/Value.h"

#include <map>
#include <string>
#include <vector>

namespace equilorien::scenarios {

// What a changeable field accepts. The interface uses it to choose an editor
// (text line, spin box, date edit, enumeration) instead of treating every value
// as text.
struct ScenarioFieldDefinition {
    std::string entityKind;
    std::string field;
    std::string label;
    ValueKind kind{ValueKind::String};
    // Allowed values for an enumeration; empty when the value is free.
    std::vector<std::string> choices;
};

[[nodiscard]] std::vector<ScenarioFieldDefinition> scenarioFieldDefinitions();
// Finds a definition, or nullptr when the field is not changeable.
[[nodiscard]] const ScenarioFieldDefinition* findScenarioField(const std::string& entityKind,
                                                               const std::string& field);

// A guided scenario: named fields with sensible defaults and a stated purpose,
// still instantiated against a real baseline so no old value is invented.
struct ScenarioTemplateField {
    std::string entityKind;
    std::string field;
    std::string label;
    ValueKind kind{ValueKind::String};
    Value defaultValue;
    std::vector<std::string> choices;
};

struct ScenarioTemplate {
    std::string id;
    std::string name;
    std::string description;
    std::vector<ScenarioTemplateField> fields;
};

[[nodiscard]] std::vector<ScenarioTemplate> builtInScenarioTemplates();

// Builds changes for a template. `entityIds` maps an entity kind to the chosen
// entity id; `values` are aligned with the template fields. The old value comes
// from the baseline (absent when the baseline does not contain it), never from
// the template.
[[nodiscard]] std::vector<ScenarioChange> instantiateScenarioTemplate(
    const ScenarioTemplate& scenarioTemplate, const std::map<std::string, std::string>& entityIds,
    const std::vector<Value>& values, const BaselineSnapshot& baseline);

} // namespace equilorien::scenarios
