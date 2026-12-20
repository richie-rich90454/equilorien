#include "TestHarness.h"

#include "Interoperability/Interchange.h"

#include <chrono>
#include <limits>
#include <string>

using namespace equilorien::interoperability;
namespace core = equilorien::core;

namespace {

template <typename T>
void expectRoundTrip(const T& document)
{
    const JsonValue json = document.toJson();
    const std::string text = serializeJson(json);
    const auto textParsed = parseJson(text);
    EXPECT_TRUE(textParsed.hasValue());
    if (!textParsed.hasValue()) {
        return;
    }
    const auto parsed = T::fromJson(textParsed.value());
    EXPECT_TRUE(parsed.hasValue());
    if (parsed.hasValue()) {
        EXPECT_EQ(parsed.value().toJson(), json);
    }
}

PlanItem sampleItem()
{
    PlanItem item;
    item.id = "item-1";
    item.title = "Study";
    item.startsAt = core::Instant(
        std::chrono::seconds(core::LocalDate{2024, 1, 15}.toEpochDays() * 86400 + 9 * 3600));
    item.duration = core::Duration::fromMinutes(90);
    item.status = "planned";
    return item;
}

// Overwrites the first plan item's serialized duration with an arbitrary
// number, so the importer sees a value it could never have produced itself.
JsonValue withFirstDuration(JsonValue document, double value)
{
    if (JsonValue::Object* root = document.asObject()) {
        for (auto& [key, child] : *root) {
            if (key != "items") {
                continue;
            }
            if (JsonValue::Array* items = child.asArray(); items != nullptr && !items->empty()) {
                if (JsonValue::Object* item = (*items)[0].asObject()) {
                    for (auto& [field, duration] : *item) {
                        if (field == "duration") {
                            duration = JsonValue(value);
                        }
                    }
                }
            }
        }
    }
    return document;
}

} // namespace

TEST(interchangeRoundTripsAllDocuments)
{
    WorkspaceDocument workspace;
    workspace.timeZone = "Europe/Berlin";
    workspace.name = "Home";
    workspace.modules = {"responsibilities", "academics"};
    workspace.settings = JsonValue::object().set("theme", "dark");
    expectRoundTrip(workspace);

    AvailabilityDocument availability;
    availability.timeZone = "Europe/Berlin";
    availability.from = core::LocalDate{2024, 1, 1};
    availability.to = core::LocalDate{2024, 1, 31};
    availability.windows.push_back(
        AvailabilityWindow{core::LocalDate{2024, 1, 2}, core::LocalTime{9, 0, 0}, core::LocalTime{11, 30, 0}, "weekly"});
    expectRoundTrip(availability);

    ScenarioDocument scenario;
    scenario.name = "Exam crunch";
    scenario.timeZone = "Europe/Berlin";
    scenario.assumptions = JsonValue::object().set("sleepHours", 7.5);
    scenario.objectives = JsonValue::object().set("minimizeStress", true);
    expectRoundTrip(scenario);

    ProfileDocument profile;
    profile.displayName = "Rjian";
    profile.preferences = JsonValue::object().set("theme", "dark");
    expectRoundTrip(profile);

    PlanDocument plan;
    plan.timeZone = "UTC";
    plan.scenarioId = "scenario-1";
    plan.items.push_back(sampleItem());
    expectRoundTrip(plan);
}

TEST(interchangeUnknownOptionalFieldTolerated)
{
    WorkspaceDocument workspace;
    workspace.name = "Home";
    JsonValue json = workspace.toJson();
    json.set("futureField", JsonValue::object().set("anything", JsonValue::array()));
    json.set("anotherUnknown", 17);

    const auto parsed = WorkspaceDocument::fromJson(json);
    EXPECT_TRUE(parsed.hasValue());
    if (parsed.hasValue()) {
        EXPECT_EQ(parsed.value().name, std::string("Home"));
    }
}

TEST(interchangeUnsupportedVersionRejected)
{
    WorkspaceDocument workspace;
    JsonValue json = workspace.toJson();
    json.set("schemaVersion", 2);
    auto parsed = WorkspaceDocument::fromJson(json);
    EXPECT_FALSE(parsed.hasValue());
    if (!parsed.hasValue()) {
        EXPECT_EQ(parsed.error().code, core::ErrorCode::Unsupported);
        EXPECT_TRUE(parsed.error().message.find("schema version") != std::string::npos);
    }

    json = workspace.toJson();
    json.set("format", kPlanFormatId);
    parsed = WorkspaceDocument::fromJson(json);
    EXPECT_FALSE(parsed.hasValue());
    if (!parsed.hasValue()) {
        EXPECT_EQ(parsed.error().code, core::ErrorCode::Unsupported);
    }

    json = workspace.toJson();
    json.set("units", "hours");
    parsed = WorkspaceDocument::fromJson(json);
    EXPECT_FALSE(parsed.hasValue());
    if (!parsed.hasValue()) {
        EXPECT_EQ(parsed.error().code, core::ErrorCode::Unsupported);
        EXPECT_TRUE(parsed.error().message.find("units") != std::string::npos);
    }
}

TEST(interchangeRequiredFieldsValidated)
{
    JsonValue root = JsonValue::object();
    root.set("format", kAvailabilityFormatId);
    root.set("schemaVersion", 1);
    root.set("units", "minutes");
    root.set("from", "2024-01-01");
    root.set("to", "2024-01-02");
    auto parsed = AvailabilityDocument::fromJson(root);
    EXPECT_FALSE(parsed.hasValue());
    if (!parsed.hasValue()) {
        EXPECT_EQ(parsed.error().code, core::ErrorCode::Validation);
        EXPECT_TRUE(parsed.error().message.find("timeZone") != std::string::npos);
    }

    root.set("timeZone", "UTC");
    root.set("from", "not-a-date");
    parsed = AvailabilityDocument::fromJson(root);
    EXPECT_FALSE(parsed.hasValue());
    if (!parsed.hasValue()) {
        EXPECT_EQ(parsed.error().code, core::ErrorCode::Validation);
    }

    JsonValue wrongType = JsonValue::object();
    wrongType.set("format", kProfileFormatId);
    wrongType.set("schemaVersion", "one");
    wrongType.set("units", "minutes");
    wrongType.set("displayName", "Name");
    const auto profile = ProfileDocument::fromJson(wrongType);
    EXPECT_FALSE(profile.hasValue());
    if (!profile.hasValue()) {
        EXPECT_EQ(profile.error().code, core::ErrorCode::Validation);
    }
}

TEST(interchangePlanUnitsAndItemValidation)
{
    PlanDocument plan;
    plan.units = "seconds";
    plan.timeZone = "UTC";
    PlanItem item = sampleItem();
    item.duration = core::Duration::fromSeconds(90);
    plan.items.push_back(item);

    const JsonValue json = plan.toJson();
    const JsonValue* items = json.find("items");
    EXPECT_TRUE(items != nullptr && items->asArray() != nullptr);
    if (items != nullptr && items->asArray() != nullptr && !items->asArray()->empty()) {
        const JsonValue* duration = (*items->asArray())[0].find("duration");
        EXPECT_TRUE(duration != nullptr);
        if (duration != nullptr) {
            EXPECT_EQ(duration->asNumber().value_or(0.0), 90.0);
        }
    }

    const auto parsed = PlanDocument::fromJson(json);
    EXPECT_TRUE(parsed.hasValue());
    if (parsed.hasValue() && !parsed.value().items.empty()) {
        EXPECT_EQ(parsed.value().items[0].duration.seconds(), std::int64_t{90});
    }

    PlanItem negative = sampleItem();
    negative.duration = core::Duration::fromSeconds(-5);
    PlanDocument invalid;
    invalid.timeZone = "UTC";
    invalid.items.push_back(negative);
    EXPECT_FALSE(PlanDocument::fromJson(invalid.toJson()).hasValue());

    PlanDocument duplicated;
    duplicated.timeZone = "UTC";
    duplicated.items.push_back(sampleItem());
    duplicated.items.push_back(sampleItem());
    EXPECT_FALSE(PlanDocument::fromJson(duplicated.toJson()).hasValue());
}

TEST(interchangeDurationCountIsRangeChecked)
{
    // A document may contain any JSON number; the importer must not pass it
    // through to an unchecked integer cast.
    PlanDocument plan;
    plan.timeZone = "UTC";
    plan.items.push_back(sampleItem());
    const JsonValue json = withFirstDuration(plan.toJson(), 1e300);
    const auto parsed = PlanDocument::fromJson(json);
    EXPECT_FALSE(parsed.hasValue());
    if (!parsed.hasValue()) {
        EXPECT_EQ(parsed.error().code, core::ErrorCode::Validation);
        EXPECT_TRUE(parsed.error().message.find("duration") != std::string::npos);
    }

    // The conversion itself stays defined for every double.
    EXPECT_EQ(durationFromCount(90.0, DurationUnit::Seconds).seconds(), std::int64_t{90});
    EXPECT_EQ(durationFromCount(-1.0, DurationUnit::Minutes).seconds(), std::int64_t{-60});
    EXPECT_EQ(durationFromCount(1e300, DurationUnit::Seconds).seconds(),
              std::numeric_limits<std::int64_t>::max());
    EXPECT_EQ(durationFromCount(std::numeric_limits<double>::quiet_NaN(), DurationUnit::Minutes).seconds(),
              std::int64_t{0});
}
