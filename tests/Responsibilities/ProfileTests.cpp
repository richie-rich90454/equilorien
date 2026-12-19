#include "TestHarness.h"

#include "Responsibilities/Profile.h"
#include "Responsibilities/Registry.h"

#include <algorithm>
#include <string>
#include <vector>

using namespace equilorien::responsibilities;
namespace core = equilorien::core;

namespace {

const FieldDefinition* findField(const ResponsibilityProfile& profile, const std::string& id)
{
    const auto it = std::find_if(profile.fields.begin(), profile.fields.end(),
        [&id](const FieldDefinition& field) { return field.id == id; });
    return it == profile.fields.end() ? nullptr : &*it;
}

std::size_t countFields(const ResponsibilityProfile& profile, const std::string& id)
{
    return static_cast<std::size_t>(std::count_if(profile.fields.begin(), profile.fields.end(),
        [&id](const FieldDefinition& field) { return field.id == id; }));
}

} // namespace

TEST(ProfileCompositionInheritsAndOverrides)
{
    const TypeRegistry& registry = TypeRegistry::builtIn();
    const ResponsibilityProfile* base = registry.find("academic.essay");
    EXPECT_TRUE(base != nullptr);
    if (base == nullptr) {
        return;
    }

    ProfileOverrides overrides;
    overrides.displayName = "Thesis essay";
    overrides.category = "academic-custom";

    FieldDefinition wordCount;
    wordCount.id = "word-count";
    wordCount.label = "Words required";
    wordCount.valueType = FieldValueType::Integer;
    overrides.fields.push_back(wordCount);

    overrides.defaults["word-count"] = std::int64_t{5000};
    overrides.modelParameters["duration.optimism"] = "0.2";
    overrides.modelBindings = {"custom.thesis-model"};
    overrides.progress = ProgressBehavior{0.95, 0.3};
    overrides.scheduling = SchedulingRules{SchedulingBehavior::ContiguousOnly, false,
        core::Duration::fromMinutes(30), 2};
    overrides.reminders = ReminderRules{{core::Duration::fromMinutes(60)}, false};
    overrides.decisionMetrics = {"custom-metric"};

    const std::optional<ResponsibilityProfile> composed = registry.compose("academic.essay", overrides);
    EXPECT_TRUE(composed.has_value());
    if (!composed) {
        return;
    }

    EXPECT_TRUE(composed->inheritsFrom.has_value());
    EXPECT_EQ(*composed->inheritsFrom, std::string("academic.essay"));
    EXPECT_EQ(composed->displayName, std::string("Thesis essay"));
    EXPECT_EQ(composed->category, std::string("academic-custom"));

    // Base fields survive; the override replaces rather than duplicates.
    EXPECT_EQ(composed->fields.size(), base->fields.size());
    EXPECT_EQ(countFields(*composed, "word-count"), std::size_t{1});
    const FieldDefinition* overridden = findField(*composed, "word-count");
    EXPECT_TRUE(overridden != nullptr);
    if (overridden != nullptr) {
        EXPECT_EQ(overridden->label, std::string("Words required"));
    }
    EXPECT_TRUE(findField(*composed, "citation-style") != nullptr);

    EXPECT_EQ(std::get<std::int64_t>(composed->defaults.at("word-count")), std::int64_t{5000});
    // Inherited defaults are still present.
    EXPECT_TRUE(composed->defaults.contains("assessment-format"));
    EXPECT_EQ(composed->modelParameters.at("duration.optimism"), std::string("0.2"));
    EXPECT_NEAR(composed->progress.completionThreshold, 0.95, 1e-12);
    EXPECT_NEAR(composed->progress.thresholdBonus, 0.3, 1e-12);
    EXPECT_TRUE(composed->scheduling.defaultBehavior == SchedulingBehavior::ContiguousOnly);
    EXPECT_FALSE(composed->scheduling.allowFragmentation);
    EXPECT_EQ(composed->scheduling.maxSessionsPerDay, 2);
    EXPECT_EQ(composed->reminders.leadTimes.size(), std::size_t{1});
    EXPECT_FALSE(composed->reminders.repeatUntilDone);
    EXPECT_EQ(composed->decisionMetrics, std::vector<std::string>{"custom-metric"});

    // Bindings are additive: the inherited model binding is not lost.
    EXPECT_TRUE(std::find(composed->modelBindings.begin(), composed->modelBindings.end(),
                  "benefit.grade-impact")
        != composed->modelBindings.end());
    EXPECT_TRUE(std::find(composed->modelBindings.begin(), composed->modelBindings.end(),
                  "custom.thesis-model")
        != composed->modelBindings.end());

    EXPECT_FALSE(registry.compose("does.not.exist", ProfileOverrides{}).has_value());
}

TEST(ProfileVersioningNeverOverwritesHistory)
{
    const TypeRegistry& registry = TypeRegistry::builtIn();
    const ResponsibilityProfile* essay = registry.find("academic.essay");
    EXPECT_TRUE(essay != nullptr);
    if (essay == nullptr) {
        return;
    }

    ProfileStore store;
    const ProfileVersionRecord first = store.registerProfile(*essay, core::Instant{});
    EXPECT_EQ(first.version, 1);

    ResponsibilityProfile changed = *essay;
    changed.displayName = "Essay, revised";
    changed.progress = ProgressBehavior{0.8, 0.1};
    const ProfileVersionRecord second = store.registerProfile(changed, core::Instant{});
    EXPECT_EQ(second.version, 2);

    EXPECT_TRUE(store.latest(essay->id) != nullptr);
    EXPECT_EQ(store.latest(essay->id)->version, 2);
    EXPECT_EQ(store.history(essay->id).size(), std::size_t{2});

    const ProfileVersionRecord* original = store.version(essay->id, 1);
    EXPECT_TRUE(original != nullptr);
    if (original != nullptr) {
        EXPECT_EQ(original->profile.displayName, essay->displayName);
        EXPECT_NEAR(original->profile.progress.completionThreshold, 0.85, 1e-12);
    }

    // A caller-supplied version number is ignored; the store owns versioning.
    ResponsibilityProfile claimed = *essay;
    claimed.version = 7;
    const ProfileVersionRecord third = store.registerProfile(claimed, core::Instant{});
    EXPECT_EQ(third.version, 3);

    // Revising an unknown profile does not invent a history entry.
    const ResponsibilityProfile* quiz = registry.find("academic.quiz");
    EXPECT_TRUE(quiz != nullptr);
    if (quiz != nullptr) {
        EXPECT_FALSE(store.revise(*quiz, core::Instant{}).has_value());
    }
    EXPECT_TRUE(store.version(essay->id, 99) == nullptr);
    EXPECT_EQ(store.profileIds().size(), std::size_t{1});
}

TEST(ProfileRecordValidationReportsIssuesAndPreservesUnknowns)
{
    const TypeRegistry& registry = TypeRegistry::builtIn();
    const ResponsibilityProfile* major = registry.find("academic.major-assessment");
    EXPECT_TRUE(major != nullptr);
    if (major == nullptr) {
        return;
    }

    FieldRecord record;
    record.profileId = major->id;
    record.values["grade-weight"] = std::string("heavy"); // wrong type
    record.values["assessment-format"] = std::string("holographic"); // unknown enum
    record.values["custom-note"] = std::string("keep me"); // unknown field

    const RecordValidationReport report = validateRecord(record, *major);
    EXPECT_TRUE(report.has(RecordIssueKind::MissingRequiredField));
    EXPECT_TRUE(report.has(RecordIssueKind::TypeMismatch));
    EXPECT_TRUE(report.has(RecordIssueKind::UnknownEnumerationValue));
    EXPECT_TRUE(report.has(RecordIssueKind::UnknownField));
    EXPECT_FALSE(report.valid());

    // Unknown data is preserved, never dropped or coerced.
    EXPECT_EQ(record.values.at("custom-note"), FieldValue{std::string("keep me")});
    EXPECT_EQ(std::get<std::string>(record.values.at("assessment-format")),
        std::string("holographic"));
}

TEST(ProfileRecordValidationAcceptsValidRecord)
{
    const TypeRegistry& registry = TypeRegistry::builtIn();
    const ResponsibilityProfile* major = registry.find("academic.major-assessment");
    EXPECT_TRUE(major != nullptr);
    if (major == nullptr) {
        return;
    }

    FieldRecord record;
    record.profileId = major->id;
    record.profileVersion = major->version;
    record.values["course"] = std::string("Calculus");
    record.values["assessment-format"] = std::string("written");
    record.values["grade-weight"] = 40.0;

    const RecordValidationReport report = validateRecord(record, *major);
    EXPECT_TRUE(report.valid());
    EXPECT_FALSE(report.has(RecordIssueKind::MissingRequiredField));
    EXPECT_FALSE(report.has(RecordIssueKind::TypeMismatch));
    EXPECT_EQ(report.count(RecordIssueKind::UnknownField), std::size_t{0});
}

TEST(ProfileFieldValueTypeMatrix)
{
    EXPECT_TRUE(fieldValueMatchesType(FieldValueType::Text, FieldValue{std::string("x")}));
    EXPECT_TRUE(fieldValueMatchesType(FieldValueType::LongText, FieldValue{std::string("x")}));
    EXPECT_TRUE(fieldValueMatchesType(FieldValueType::Enumeration, FieldValue{std::string("x")}));
    EXPECT_TRUE(fieldValueMatchesType(FieldValueType::Ordinal, FieldValue{std::string("x")}));
    EXPECT_TRUE(fieldValueMatchesType(FieldValueType::Reference, FieldValue{std::string("x")}));
    EXPECT_TRUE(fieldValueMatchesType(FieldValueType::Integer, FieldValue{std::int64_t{3}}));
    EXPECT_TRUE(fieldValueMatchesType(FieldValueType::Decimal, FieldValue{1.5}));
    EXPECT_TRUE(fieldValueMatchesType(FieldValueType::Percentage, FieldValue{42.0}));
    EXPECT_TRUE(fieldValueMatchesType(FieldValueType::PercentagePoints, FieldValue{2.5}));
    EXPECT_TRUE(fieldValueMatchesType(FieldValueType::Duration, FieldValue{core::Duration::fromMinutes(5)}));
    EXPECT_TRUE(fieldValueMatchesType(FieldValueType::Date, FieldValue{core::LocalDate{}}));
    EXPECT_TRUE(fieldValueMatchesType(FieldValueType::DateTime, FieldValue{core::Instant{}}));
    EXPECT_TRUE(fieldValueMatchesType(FieldValueType::Boolean, FieldValue{true}));
    EXPECT_TRUE(fieldValueMatchesType(FieldValueType::List, FieldValue{std::vector<std::string>{"a"}}));

    EXPECT_FALSE(fieldValueMatchesType(FieldValueType::Text, FieldValue{std::int64_t{1}}));
    EXPECT_FALSE(fieldValueMatchesType(FieldValueType::Integer, FieldValue{1.5}));
    EXPECT_FALSE(fieldValueMatchesType(FieldValueType::Boolean, FieldValue{std::string("true")}));
    EXPECT_FALSE(fieldValueMatchesType(FieldValueType::Duration, FieldValue{60.0}));
    EXPECT_FALSE(fieldValueMatchesType(FieldValueType::List, FieldValue{std::string("a")}));
}
