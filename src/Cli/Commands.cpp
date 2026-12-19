#include "Commands.h"

#include "Allocation/Allocator.h"
#include "Core/Time.h"
#include "Core/Types.h"
#include "Interoperability/Interchange.h"
#include "Interoperability/Ics.h"
#include "Interoperability/Json.h"
#include "Persistence/Connection.h"
#include "Persistence/Database.h"
#include "Persistence/Repositories.h"
#include "Responsibilities/Registry.h"
#include "Scheduling/Entities.h"
#include "Scheduling/Scheduler.h"
#include "Scheduling/Validator.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace equilorien::cli {

namespace {

constexpr std::size_t kMaxInputBytes = 32u * 1024u * 1024u;

std::string formatDuration(core::Duration duration)
{
    std::ostringstream stream;
    stream << duration.minutes() << " min";
    return stream.str();
}

std::string formatInstant(core::Instant instant)
{
    const core::FixedOffsetZoneConverter converter;
    const core::ZonedDateTime local = converter.toLocal(instant, "UTC");
    std::ostringstream stream;
    stream << local.date.toIsoString() << ' ' << std::setw(2) << std::setfill('0') << local.time.hour << ':'
           << std::setw(2) << local.time.minute;
    return stream.str();
}

core::Result<std::string> readTextFile(const std::string& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return core::makeError(core::ErrorCode::Io, "cannot open file", path);
    }
    std::string content;
    char buffer[64 * 1024];
    while (file) {
        file.read(buffer, sizeof(buffer));
        content.append(buffer, static_cast<std::size_t>(file.gcount()));
        if (content.size() > kMaxInputBytes) {
            return core::makeError(core::ErrorCode::ResourceExhausted, "file exceeds the size limit", path);
        }
    }
    if (!file.eof()) {
        return core::makeError(core::ErrorCode::Io, "read error", path);
    }
    return content;
}

core::Result<interoperability::JsonValue> readJsonFile(const std::string& path)
{
    const auto text = readTextFile(path);
    if (!text) {
        return text.error();
    }
    return interoperability::parseJson(text.value());
}

int reportError(const core::Error& error)
{
    std::cerr << "error: " << error.describe() << "\n";
    return 1;
}

int usageError(const std::string& message)
{
    std::cerr << "error: " << message << "\n";
    return 2;
}

struct BenchmarkFixture {
    std::string name;
    allocation::AllocationProblem problem;
    allocation::BenefitFunction benefit;
    int repetitions{10};
};

allocation::AllocationCandidate candidate(const std::string& id, int maximumMinutes, int incrementMinutes = 15)
{
    return allocation::AllocationCandidate{
        id,
        id,
        "benchmark",
        "",
        core::Duration{},
        core::Duration::fromMinutes(maximumMinutes),
        core::Duration::fromMinutes(incrementMinutes),
        false,
        1.0};
}

allocation::BenefitFunction tableBenefit(const std::map<std::string, std::vector<double>>& blocks,
                                         double minutesPerBlock = 15.0)
{
    return [blocks, minutesPerBlock](const allocation::AllocationCandidate& c, core::Duration effort) {
        const auto found = blocks.find(c.id);
        if (found == blocks.end()) {
            return 0.0;
        }
        const auto count = static_cast<std::size_t>(std::max(0.0, effort.minutes() / minutesPerBlock));
        double total = 0.0;
        for (std::size_t i = 0; i < count && i < found->second.size(); ++i) {
            total += found->second[i];
        }
        return total;
    };
}

BenchmarkFixture referenceFixture(const std::string& name, int minutes)
{
    BenchmarkFixture fixture;
    fixture.name = name;
    fixture.repetitions = 200;
    fixture.problem.budget = core::Duration::fromMinutes(minutes);
    fixture.problem.objectiveId = "combined-course-grade-improvement";
    fixture.problem.candidates = {
        candidate("chemistry", 90), candidate("calculus", 45), candidate("english", 30), candidate("history", 120)};
    fixture.benefit = tableBenefit({
        {"chemistry", {0.72, 0.54, 0.45, 0.36, 0.27, 0.18}},
        {"calculus", {0.24, 0.12, 0.06}},
        {"english", {0.48, 0.16}},
        {"history", {0.60, 0.60, 0.40, 0.40, 0.30, 0.20, 0.10, 0.10}},
    });
    return fixture;
}

BenchmarkFixture syntheticFixture(const std::string& name, int candidateCount, int blocksEach, int budgetMinutes,
                                  int repetitions)
{
    BenchmarkFixture fixture;
    fixture.name = name;
    fixture.repetitions = repetitions;
    fixture.problem.budget = core::Duration::fromMinutes(budgetMinutes);
    fixture.problem.objectiveId = "synthetic-marginal-utility";
    std::map<std::string, std::vector<double>> tables;
    for (int i = 0; i < candidateCount; ++i) {
        const std::string id = "candidate-" + std::to_string(i);
        fixture.problem.candidates.push_back(candidate(id, blocksEach * 15));
        std::vector<double> values;
        const double ceiling = 4.0 + static_cast<double>(i % 7);
        const double efficiency = 0.15 + 0.05 * static_cast<double>(i % 5);
        double previous = 0.0;
        for (int block = 0; block < blocksEach; ++block) {
            const double t = static_cast<double>(block + 1) * 15.0;
            const double value = ceiling * (1.0 - std::exp(-efficiency * t / 60.0));
            values.push_back(std::max(0.0, value - previous));
            previous = value;
        }
        tables[id] = values;
    }
    fixture.benefit = tableBenefit(tables);
    return fixture;
}

template <typename Solver>
void measure(const char* label, int repetitions, Solver solver, const allocation::AllocationResult& expected)
{
    double bestMs = 1e300;
    allocation::AllocationResult last;
    for (int i = 0; i < repetitions; ++i) {
        const auto start = std::chrono::steady_clock::now();
        last = solver();
        const auto stop = std::chrono::steady_clock::now();
        const double ms = std::chrono::duration<double, std::milli>(stop - start).count();
        bestMs = std::min(bestMs, ms);
    }
    std::cout << "  " << std::left << std::setw(8) << label << " objective=" << last.objectiveValue
              << " best_ms=" << bestMs << " status=" << core::toString(last.status) << "\n";
    if (std::fabs(last.objectiveValue - expected.objectiveValue) > 1e-9) {
        std::cout << "  warning: objective differs from the first solver (" << expected.objectiveValue << ")\n";
    }
}

} // namespace

void printUsage(std::ostream& out)
{
    out << "Equilorien command-line tool\n"
        << "\n"
        << "Usage:\n"
        << "  equilorien-cli validate-database <file>\n"
        << "  equilorien-cli evaluate-scenario <file>\n"
        << "  equilorien-cli validate-plan <file>\n"
        << "  equilorien-cli benchmark <fixture>\n"
        << "  equilorien-cli inspect-profile <file>\n"
        << "  equilorien-cli list-presets\n"
        << "  equilorien-cli create-database <file>\n"
        << "  equilorien-cli import-ics <ics-file> <database>\n"
        << "  equilorien-cli export-ics <database> <ics-file>\n"
        << "\n"
        << "All commands are read-only except create-database and import-ics.\n"
        << "Exit status: 0 success, 1 invalid input or failed check, 2 usage error.\n"
        << "\n"
        << "evaluate-scenario reads an equilorien-scenario JSON document whose\n"
        << "\"assumptions\" object contains an allocation model:\n"
        << "  budgetMinutes: number\n"
        << "  candidates: [ { id, maxMinutes, minimumMinutes?, incrementMinutes?,\n"
        << "                  objectiveScale?, blocks: [benefit per increment] } ]\n"
        << "\n"
        << "benchmark fixtures: reference-150, reference-195, synthetic-small,\n"
        << "synthetic-medium, synthetic-large\n";
}

int runValidateDatabase(const std::vector<std::string>& args)
{
    if (args.size() != 1) {
        return usageError("validate-database expects exactly one database path");
    }
    const auto status = persistence::inspectDatabase(args.front());
    if (!status) {
        return reportError(status.error());
    }
    const auto& value = status.value();
    std::cout << "kind=" << persistence::toString(value.kind) << "\n"
              << "application_id=" << value.applicationId << "\n"
              << "user_version=" << value.userVersion << "\n"
              << "equilorien=" << (value.isEquilorien() ? "yes" : "no") << "\n";
    if (!value.detail.empty()) {
        std::cout << "detail=" << value.detail << "\n";
    }
    if (!value.isEquilorien()) {
        return 1;
    }
    const auto integrity = persistence::integrityCheck(args.front());
    if (!integrity) {
        return reportError(integrity.error());
    }
    std::cout << "integrity=" << integrity.value() << "\n";
    if (integrity.value() != "ok") {
        return 1;
    }
    return value.kind == persistence::DatabaseKind::NewerEquilorien ? 1 : 0;
}

int runEvaluateScenario(const std::vector<std::string>& args)
{
    if (args.size() != 1) {
        return usageError("evaluate-scenario expects exactly one scenario file");
    }
    const auto document = readJsonFile(args.front());
    if (!document) {
        return reportError(document.error());
    }
    const auto scenario = interoperability::ScenarioDocument::fromJson(document.value());
    if (!scenario) {
        return reportError(scenario.error());
    }

    std::cout << "scenario=" << scenario.value().name << "\n"
              << "schema_version=" << scenario.value().schemaVersion << "\n"
              << "units=" << scenario.value().units << "\n";

    const interoperability::JsonValue* assumptions = scenario.value().assumptions.asObject()
        ? &scenario.value().assumptions
        : nullptr;
    const interoperability::JsonValue* budgetValue = assumptions ? assumptions->find("budgetMinutes") : nullptr;
    const interoperability::JsonValue* candidatesValue = assumptions ? assumptions->find("candidates") : nullptr;
    if (budgetValue == nullptr || !budgetValue->asNumber() || candidatesValue == nullptr
        || candidatesValue->asArray() == nullptr) {
        return reportError(core::makeError(
            core::ErrorCode::InvalidArgument,
            "scenario assumptions contain no allocation model (budgetMinutes and candidates are required)",
            args.front()));
    }

    allocation::AllocationProblem problem;
    problem.budget = core::Duration::fromMinutes(*budgetValue->asNumber());
    problem.objectiveId = "scenario-objective";

    std::map<std::string, std::vector<double>> blocks;
    std::map<std::string, double> increments;
    for (const auto& element : *candidatesValue->asArray()) {
        const interoperability::JsonValue* id = element.find("id");
        const interoperability::JsonValue* maxMinutes = element.find("maxMinutes");
        const interoperability::JsonValue* blockValues = element.find("blocks");
        if (id == nullptr || id->asString() == nullptr || maxMinutes == nullptr || !maxMinutes->asNumber()
            || blockValues == nullptr || blockValues->asArray() == nullptr) {
            return reportError(core::makeError(
                core::ErrorCode::InvalidArgument,
                "each candidate needs id, maxMinutes and a blocks array"));
        }
        const std::string candidateId = *id->asString();
        const auto minimum = element.find("minimumMinutes");
        const auto increment = element.find("incrementMinutes");
        const auto scale = element.find("objectiveScale");
        const double incrementMinutes = increment && increment->asNumber() ? *increment->asNumber() : 15.0;
        if (incrementMinutes <= 0.0) {
            return reportError(core::makeError(core::ErrorCode::InvalidArgument, "incrementMinutes must be positive"));
        }
        problem.candidates.push_back(allocation::AllocationCandidate{
            candidateId,
            candidateId,
            "scenario",
            "",
            core::Duration::fromMinutes(minimum && minimum->asNumber() ? *minimum->asNumber() : 0.0),
            core::Duration::fromMinutes(*maxMinutes->asNumber()),
            core::Duration::fromMinutes(incrementMinutes),
            minimum && minimum->asNumber() && *minimum->asNumber() > 0.0,
            scale && scale->asNumber() ? *scale->asNumber() : 1.0});

        std::vector<double> values;
        for (const auto& value : *blockValues->asArray()) {
            if (!value.asNumber()) {
                return reportError(core::makeError(core::ErrorCode::InvalidArgument, "blocks must be numbers"));
            }
            values.push_back(*value.asNumber());
        }
        blocks[candidateId] = std::move(values);
        increments[candidateId] = incrementMinutes;
    }

    const auto benefit = [blocks, increments](const allocation::AllocationCandidate& c, core::Duration effort) {
        const auto found = blocks.find(c.id);
        const auto increment = increments.find(c.id);
        if (found == blocks.end() || increment == increments.end() || increment->second <= 0.0) {
            return 0.0;
        }
        const auto count = static_cast<std::size_t>(std::max(0.0, effort.minutes() / increment->second));
        double total = 0.0;
        for (std::size_t i = 0; i < count && i < found->second.size(); ++i) {
            total += found->second[i];
        }
        return total;
    };

    allocation::AllocationResult exact = allocation::solveDynamicProgram(problem, benefit);
    if (exact.status == core::SolverStatus::NoFeasibleWithinLimit) {
        exact = allocation::solveMarginal(problem, benefit);
    }
    if (exact.status == core::SolverStatus::InvalidInput || exact.status == core::SolverStatus::Infeasible) {
        return reportError(core::makeError(core::ErrorCode::Validation, exact.statusDetail));
    }
    std::cout << "objective=" << exact.objectiveValue << "\n"
              << "solver_status=" << core::toString(exact.status) << "\n";
    for (const auto& entry : exact.entries) {
        std::cout << "  " << entry.candidateId << " allocated=" << formatDuration(entry.allocated)
                  << " benefit=" << entry.benefit << "\n";
    }
    const auto marginal = allocation::solveMarginal(problem, benefit);
    std::cout << "marginal_objective=" << marginal.objectiveValue
              << " marginal_status=" << core::toString(marginal.status) << "\n";
    return 0;
}

int runValidatePlan(const std::vector<std::string>& args)
{
    if (args.size() != 1) {
        return usageError("validate-plan expects exactly one plan file");
    }
    const auto document = readJsonFile(args.front());
    if (!document) {
        return reportError(document.error());
    }
    const auto planDocument = interoperability::PlanDocument::fromJson(document.value());
    if (!planDocument) {
        return reportError(planDocument.error());
    }
    const auto& items = planDocument.value().items;
    if (items.empty()) {
        std::cout << "items=0\ncheck=ok\n";
        return 0;
    }

    scheduling::SchedulingInput input;
    scheduling::Plan plan;
    std::optional<core::Instant> earliest;
    std::optional<core::Instant> latest;
    const std::string owner = "plan-owner";
    for (const auto& item : items) {
        scheduling::Activity activity;
        activity.id = item.id;
        activity.responsibilityId = item.id;
        activity.title = item.title;
        activity.remainingEffort = item.duration;
        activity.participantIds = {owner};
        input.activities.push_back(activity);

        if (!item.startsAt) {
            plan.unallocated.push_back(scheduling::UnallocatedActivity{
                item.id, item.duration, "no scheduled time in the plan document"});
            continue;
        }
        const core::Instant start = *item.startsAt;
        const core::Instant end = start + std::chrono::seconds(item.duration.seconds());
        earliest = earliest ? std::min(*earliest, start) : start;
        latest = latest ? std::max(*latest, end) : end;

        scheduling::PlanSession session;
        session.id = item.id;
        session.activityId = item.id;
        session.interval = core::Interval{start, end};
        session.participantIds = {owner};
        session.effort = item.duration;
        plan.sessions.push_back(session);
    }

    input.horizon = earliest && latest ? core::Interval{*earliest, *latest}
                                       : core::Interval{core::Instant{}, core::Instant{}};
    plan.status = core::SolverStatus::FeasibleHeuristic;

    const scheduling::ValidationReport report = scheduling::validatePlan(input, plan);
    std::cout << "items=" << items.size() << "\n"
              << "sessions=" << plan.sessions.size() << "\n"
              << "unallocated=" << plan.unallocated.size() << "\n";
    for (const auto& session : plan.sessions) {
        std::cout << "session=" << session.id << " from=" << formatInstant(session.interval.begin())
                  << " to=" << formatInstant(session.interval.end()) << "\n";
    }
    for (const auto& issue : report.issues) {
        const char* severity = issue.severity == scheduling::IssueSeverity::Error ? "error"
            : issue.severity == scheduling::IssueSeverity::Warning            ? "warning"
                                                                             : "info";
        std::cout << severity << " code=" << issue.code << " entity=" << issue.entityId
                  << " message=" << issue.message << "\n";
    }
    std::cout << "check=" << (report.hasErrors() ? "failed" : "ok") << "\n";
    return report.hasErrors() ? 1 : 0;
}

int runBenchmark(const std::vector<std::string>& args)
{
    if (args.size() != 1) {
        return usageError("benchmark expects exactly one fixture name");
    }
    const std::string name = args.front();

    std::vector<BenchmarkFixture> fixtures;
    if (name == "reference-150") {
        fixtures.push_back(referenceFixture(name, 150));
    } else if (name == "reference-195") {
        fixtures.push_back(referenceFixture(name, 195));
    } else if (name == "synthetic-small") {
        fixtures.push_back(syntheticFixture(name, 10, 8, 600, 50));
    } else if (name == "synthetic-medium") {
        fixtures.push_back(syntheticFixture(name, 50, 12, 3000, 10));
    } else if (name == "synthetic-large") {
        fixtures.push_back(syntheticFixture(name, 200, 16, 12000, 3));
    } else {
        return usageError("unknown fixture '" + name + "'");
    }

    for (const auto& fixture : fixtures) {
        std::cout << "fixture=" << fixture.name << " repetitions=" << fixture.repetitions << "\n";
        const allocation::AllocationResult greedy = allocation::solveMarginal(fixture.problem, fixture.benefit);
        measure("greedy", fixture.repetitions, [&] { return allocation::solveMarginal(fixture.problem, fixture.benefit); }, greedy);
        const allocation::AllocationResult exact =
            allocation::solveDynamicProgram(fixture.problem, fixture.benefit);
        measure("dp", fixture.repetitions, [&] { return allocation::solveDynamicProgram(fixture.problem, fixture.benefit); }, exact);
    }
    return 0;
}

int runInspectProfile(const std::vector<std::string>& args)
{
    if (args.size() != 1) {
        return usageError("inspect-profile expects exactly one profile file");
    }
    const auto document = readJsonFile(args.front());
    if (!document) {
        return reportError(document.error());
    }
    const auto profileDocument = interoperability::ProfileDocument::fromJson(document.value());
    if (!profileDocument) {
        return reportError(profileDocument.error());
    }
    const auto& profile = profileDocument.value();
    std::cout << "display_name=" << profile.displayName << "\n"
              << "schema_version=" << profile.schemaVersion << "\n"
              << "units=" << profile.units << "\n";
    if (!profile.timeZone.empty()) {
        std::cout << "time_zone=" << profile.timeZone << "\n";
    }
    std::cout << "preferences=" << interoperability::serializeJson(profile.preferences) << "\n";

    const interoperability::JsonValue* preset = profile.preferences.find("presetId");
    if (preset == nullptr || preset->asString() == nullptr) {
        std::cout << "preset=none\n";
        return 0;
    }
    const auto& registry = responsibilities::TypeRegistry::builtIn();
    const auto* definition = registry.find(*preset->asString());
    if (definition == nullptr) {
        std::cout << "preset=" << *preset->asString() << " resolved=no\n";
        return 1;
    }
    std::cout << "preset=" << definition->id << " name=" << definition->displayName
              << " category=" << definition->category << " version=" << definition->version << "\n";
    for (const auto& field : definition->fields) {
        std::cout << "  field=" << field.id << " type=" << responsibilities::toString(field.valueType)
                  << " label=\"" << field.label << "\""
                  << (field.required ? " required" : "")
                  << (field.advanced ? " advanced" : "")
                  << " section=" << field.section << "\n";
    }
    for (const auto& binding : definition->modelBindings) {
        std::cout << "  model=" << binding << "\n";
    }
    return 0;
}

int runListPresets(const std::vector<std::string>& args)
{
    if (!args.empty()) {
        return usageError("list-presets takes no arguments");
    }
    const auto& registry = responsibilities::TypeRegistry::builtIn();
    for (const auto& group : registry.groups()) {
        std::cout << "group=" << group.id << " name=\"" << group.displayName << "\" category="
                  << responsibilities::toString(group.category) << "\n";
        for (const auto& id : group.presetIds) {
            const auto* preset = registry.find(id);
            std::cout << "  preset=" << id << " name=\"" << (preset != nullptr ? preset->displayName : id)
                      << "\" fields=" << (preset != nullptr ? preset->fields.size() : 0)
                      << " models=" << (preset != nullptr ? preset->modelBindings.size() : 0) << "\n";
        }
    }
    std::cout << "total=" << registry.size() << "\n";
    return 0;
}

int runCreateDatabase(const std::vector<std::string>& args){
    if (args.size() != 1) {
        return usageError("create-database expects exactly one path");
    }
    const auto status = persistence::createNewDatabase(args.front());
    if (!status) {
        return reportError(status.error());
    }
    std::cout << "created=" << args.front() << "\n";
    return 0;
}

int runImportIcs(const std::vector<std::string>& args)
{
    if (args.size() != 2) {
        return usageError("import-ics expects <ics-file> <database>");
    }
    const auto text = readTextFile(args[0]);
    if (!text) {
        return reportError(text.error());
    }

    interoperability::IcsImportOptions options;
    // No time-zone database is available here: TZID values are reported rather
    // than silently reinterpreted as UTC. Floating times are declared UTC.
    options.floatingTimeZone = "UTC";
    options.sourceName = args[0];
    const auto imported = interoperability::importIcs(text.value(), options);
    if (!imported) {
        return reportError(imported.error());
    }

    const auto status = persistence::inspectDatabase(args[1]);
    if (!status) {
        return reportError(status.error());
    }
    if (status.value().kind != persistence::DatabaseKind::CurrentEquilorien) {
        std::cerr << "error: not a current Equilorien database: " << persistence::toString(status.value().kind)
                  << "\n";
        return 1;
    }

    auto connection = persistence::Connection::open(args[1], persistence::OpenMode::ReadWrite);
    if (!connection) {
        return reportError(connection.error());
    }
    const auto calendar = persistence::defaultCalendarId(connection.value(), true);
    if (!calendar) {
        return reportError(calendar.error());
    }
    persistence::CalendarEventRepository repository(connection.value());

    int created = 0;
    int skipped = 0;
    int unresolved = 0;
    for (const auto& event : imported.value().events) {
        std::optional<core::Instant> start = event.start.instant;
        std::optional<core::Instant> end;
        if (!start) {
            if (!event.start.dateOnly) {
                ++unresolved;
                continue;
            }
            // All-day values carry no instant by design; store them at UTC
            // midnight of the calendar date.
            start = core::Instant(std::chrono::seconds(event.start.date.toEpochDays() * 86400));
            end = *start + std::chrono::seconds(86400);
        }
        if (event.end && event.end->instant) {
            end = event.end->instant;
        } else if (event.duration) {
            end = *start + std::chrono::seconds(event.duration->seconds());
        } else if (!end) {
            end = *start + std::chrono::hours(1);
        }

        // Pragmatic external identity: an identical title and interval is the
        // same event. The full UID/SEQUENCE reconciliation lives in the
        // interoperability module and needs a UID column to be persisted.
        const auto existing = repository.listInRange(*start, *end, 1000, 0);
        if (!existing) {
            return reportError(existing.error());
        }
        bool duplicate = false;
        for (const auto& record : existing.value().items) {
            if (record.title == event.summary && record.startsAt == *start && record.endsAt == *end) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) {
            ++skipped;
            continue;
        }

        persistence::CalendarEventRecord record;
        record.calendarId = calendar.value();
        record.title = event.summary.empty() ? "(untitled event)" : event.summary;
        record.description = event.description;
        record.startsAt = *start;
        record.endsAt = *end;
        record.allDay = event.start.dateOnly;
        record.location = event.location;
        record.status = event.status.empty() ? "confirmed" : event.status;
        const auto inserted = repository.insert(record);
        if (!inserted) {
            return reportError(inserted.error());
        }
        ++created;
    }

    std::cout << "events=" << imported.value().events.size() << " created=" << created
              << " skipped=" << skipped << " unresolved=" << unresolved << "\n";
    for (const auto& diagnostic : imported.value().diagnostics) {
        std::cout << (diagnostic.severity == interoperability::IcsDiagnostic::Severity::Error ? "error " : "warning ")
                  << diagnostic.context << ": " << diagnostic.message << "\n";
    }
    return 0;
}

int runExportIcs(const std::vector<std::string>& args)
{
    if (args.size() != 2) {
        return usageError("export-ics expects <database> <ics-file>");
    }
    const auto status = persistence::inspectDatabase(args[0]);
    if (!status) {
        return reportError(status.error());
    }
    if (status.value().kind != persistence::DatabaseKind::CurrentEquilorien) {
        std::cerr << "error: not a current Equilorien database: " << persistence::toString(status.value().kind)
                  << "\n";
        return 1;
    }
    auto connection = persistence::Connection::open(args[0], persistence::OpenMode::ReadOnly);
    if (!connection) {
        return reportError(connection.error());
    }
    persistence::CalendarEventRepository repository(connection.value());
    const core::Instant from(std::chrono::seconds(0));
    const core::Instant to(std::chrono::seconds(7258118400LL)); // 2200-01-01
    const auto page = repository.listInRange(from, to, 100000, 0);
    if (!page) {
        return reportError(page.error());
    }

    const core::FixedOffsetZoneConverter converter;
    std::vector<interoperability::IcsEvent> events;
    for (const auto& record : page.value().items) {
        interoperability::IcsEvent event;
        event.uid = record.id;
        event.summary = record.title;
        event.description = record.description;
        event.location = record.location;
        event.status = record.status;
        event.dtstamp = interoperability::formatIcsUtc(record.updatedAt);

        const core::ZonedDateTime starts = converter.toLocal(record.startsAt, "UTC");
        event.start.dateOnly = record.allDay;
        event.start.utc = !record.allDay;
        event.start.date = starts.date;
        event.start.time = starts.time;
        event.start.instant = record.startsAt;
        if (!record.allDay) {
            const core::ZonedDateTime ends = converter.toLocal(record.endsAt, "UTC");
            interoperability::IcsDateTime end;
            end.utc = true;
            end.date = ends.date;
            end.time = ends.time;
            end.instant = record.endsAt;
            event.end = end;
        }
        events.push_back(std::move(event));
    }

    const std::string text = interoperability::exportIcs(events, {});
    std::ofstream output(args[1], std::ios::binary);
    if (!output) {
        return reportError(core::makeError(core::ErrorCode::Io, "cannot open output file", args[1]));
    }
    output << text;
    if (!output) {
        return reportError(core::makeError(core::ErrorCode::Io, "write failed", args[1]));
    }
    std::cout << "exported=" << events.size() << " path=" << args[1] << "\n";
    return 0;
}

} // namespace equilorien::cli
