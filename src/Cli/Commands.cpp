#include "Commands.h"

#include "Allocation/Allocator.h"
#include "Core/Time.h"
#include "Core/Types.h"
#include "Core/Uuid.h"
#include "Interoperability/Csv.h"
#include "Interoperability/Ics.h"
#include "Interoperability/Interchange.h"
#include "Interoperability/Json.h"
#include "Persistence/Attachments.h"
#include "Persistence/Connection.h"
#include "Persistence/Database.h"
#include "Persistence/Repositories.h"
#include "Persistence/Statement.h"
#include "Persistence/Transaction.h"
#include "Responsibilities/Registry.h"
#include "Scheduling/Entities.h"
#include "Scheduling/Scheduler.h"
#include "Scheduling/Validator.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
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

// Removes every --json option and reports whether it was present.
bool takeJsonFlag(std::vector<std::string>& args)
{
    const std::size_t before = args.size();
    args.erase(std::remove(args.begin(), args.end(), std::string("--json")), args.end());
    return args.size() != before;
}

void printJson(const interoperability::JsonValue& value)
{
    std::cout << interoperability::serializeJson(value, true) << "\n";
}

// FNV-1a over the canonical text of an input snapshot.
std::string snapshotHash(const std::string& canonicalInput)
{
    std::uint64_t hash = 1469598103934665603ULL;
    for (const char c : canonicalInput) {
        hash ^= static_cast<std::uint64_t>(static_cast<unsigned char>(c));
        hash *= 1099511628211ULL;
    }
    std::ostringstream stream;
    stream << std::hex << std::setw(16) << std::setfill('0') << hash;
    return stream.str();
}

constexpr const char* kAllocationModelVersion = "equilorien-allocation-1";

interoperability::JsonValue reproducibilityRecord(const std::string& inputHash, const std::string& objective,
                                                  const std::string& solver, const interoperability::JsonValue& limits,
                                                  core::SolverStatus status, double objectiveValue,
                                                  const std::vector<std::string>& actions)
{
    interoperability::JsonValue record = interoperability::JsonValue::object();
    record.set("input_snapshot_hash", inputHash);
    record.set("model_version", kAllocationModelVersion);
    record.set("objective", objective);
    record.set("solver", solver);
    record.set("limits", limits);
    record.set("seed", interoperability::JsonValue(nullptr));
    record.set("status", core::toString(status));
    record.set("objective_value", objectiveValue);
    interoperability::JsonValue actionArray = interoperability::JsonValue::array();
    for (const auto& action : actions) {
        actionArray.push(action);
    }
    record.set("recommended_actions", actionArray);
    return record;
}

struct BenchmarkFixture {
    std::string name;
    allocation::AllocationProblem problem;
    allocation::BenefitFunction benefit;
    int repetitions{10};
};

allocation::AllocationCandidate candidate(const std::string& id, int maximumMinutes, int incrementMinutes = 15)
{
    return allocation::AllocationCandidate{id,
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
    fixture.problem.candidates = {candidate("chemistry", 90), candidate("calculus", 45), candidate("english", 30),
                                  candidate("history", 120)};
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

struct Measurement {
    std::string label;
    double bestMs{0.0};
    double objective{0.0};
    core::SolverStatus status{core::SolverStatus::InvalidInput};
};

template <typename Solver>
Measurement measure(const char* label, int repetitions, Solver solver, const allocation::AllocationResult& expected,
                    bool printText)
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
    if (printText) {
        std::cout << "  " << std::left << std::setw(8) << label << " objective=" << last.objectiveValue
                  << " best_ms=" << bestMs << " status=" << core::toString(last.status) << "\n";
        if (std::fabs(last.objectiveValue - expected.objectiveValue) > 1e-9) {
            std::cout << "  warning: objective differs from the first solver (" << expected.objectiveValue << ")\n";
        }
    }
    return Measurement{label, bestMs, last.objectiveValue, last.status};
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
        << "  equilorien-cli prepare-transfer <database> <destination>\n"
        << "  equilorien-cli attachments-check <database>\n"
        << "  equilorien-cli attachments-relocate <database> <source-root> <destination-root> [--copy]\n"
        << "  equilorien-cli export-package <database> <destination-directory>\n"
        << "  equilorien-cli import-csv <kind> <csv-file> <database> [--map <column>=<field>]...\n"
        << "                  [--duplicates skip|keep] [--dry-run]\n"
        << "  equilorien-cli export-csv <kind> <database> <csv-file>\n"
        << "  equilorien-cli export-scenario <database> <scenario-id> <output-json>\n"
        << "  equilorien-cli export-document <kind> <input> <output>\n"
        << "  equilorien-cli import-document <kind> <input> [--database <db>] [--participant <id>] [--id <uuid>]\n"
        << "\n"
        << "Every command accepts --json for machine-readable output.\n"
        << "Document kinds: workspace, availability, scenario, profile, plan.\n"
        << "Record kinds (import-csv/export-csv): responsibility, participant,\n"
        << "availability, grade-record, assessment, calendar-entry, resource,\n"
        << "historical-session.\n"
        << "export-document rewrites a versioned document in the canonical\n"
        << "current-version form; import-document validates it and prints a\n"
        << "summary without modifying any workspace.\n"
        << "\n"
        << "Commands that modify a workspace: import-ics, import-csv,\n"
        << "import-document with --database, and attachments-relocate.\n"
        << "create-database creates a new file; prepare-transfer checkpoints the\n"
        << "source WAL and writes a verified copy; export commands only write the\n"
        << "files you name.\n"
        << "export-package copies the database plus its external attachments.\n"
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
    std::vector<std::string> rest = args;
    const bool json = takeJsonFlag(rest);
    if (rest.size() != 1) {
        return usageError("validate-database expects exactly one database path");
    }
    const auto status = persistence::inspectDatabase(rest.front());
    if (!status) {
        return reportError(status.error());
    }
    const auto& value = status.value();
    if (!json) {
        std::cout << "kind=" << persistence::toString(value.kind) << "\n"
                  << "application_id=" << value.applicationId << "\n"
                  << "user_version=" << value.userVersion << "\n"
                  << "equilorien=" << (value.isEquilorien() ? "yes" : "no") << "\n";
        if (!value.detail.empty()) {
            std::cout << "detail=" << value.detail << "\n";
        }
    }
    if (!value.isEquilorien()) {
        if (json) {
            interoperability::JsonValue report = interoperability::JsonValue::object();
            report.set("file", rest.front());
            report.set("kind", persistence::toString(value.kind));
            report.set("application_id", static_cast<std::int64_t>(value.applicationId));
            report.set("user_version", value.userVersion);
            report.set("equilorien", false);
            report.set("detail", value.detail);
            printJson(report);
        }
        return 1;
    }
    const auto integrity = persistence::integrityCheck(rest.front());
    if (!integrity) {
        return reportError(integrity.error());
    }
    if (json) {
        interoperability::JsonValue report = interoperability::JsonValue::object();
        report.set("file", rest.front());
        report.set("kind", persistence::toString(value.kind));
        report.set("application_id", static_cast<std::int64_t>(value.applicationId));
        report.set("user_version", value.userVersion);
        report.set("equilorien", true);
        report.set("detail", value.detail);
        report.set("integrity", integrity.value());
        printJson(report);
    } else {
        std::cout << "integrity=" << integrity.value() << "\n";
    }
    if (integrity.value() != "ok") {
        return 1;
    }
    return value.kind == persistence::DatabaseKind::NewerEquilorien ? 1 : 0;
}

int runEvaluateScenario(const std::vector<std::string>& args)
{
    std::vector<std::string> rest = args;
    const bool json = takeJsonFlag(rest);
    if (rest.size() != 1) {
        return usageError("evaluate-scenario expects exactly one scenario file");
    }
    const auto document = readJsonFile(rest.front());
    if (!document) {
        return reportError(document.error());
    }
    const auto scenario = interoperability::ScenarioDocument::fromJson(document.value());
    if (!scenario) {
        return reportError(scenario.error());
    }

    if (!json) {
        std::cout << "scenario=" << scenario.value().name << "\n"
                  << "schema_version=" << scenario.value().schemaVersion << "\n"
                  << "units=" << scenario.value().units << "\n";
    }

    const interoperability::JsonValue* assumptions =
        scenario.value().assumptions.asObject() ? &scenario.value().assumptions : nullptr;
    const interoperability::JsonValue* budgetValue = assumptions ? assumptions->find("budgetMinutes") : nullptr;
    const interoperability::JsonValue* candidatesValue = assumptions ? assumptions->find("candidates") : nullptr;
    if (budgetValue == nullptr || !budgetValue->asNumber() || candidatesValue == nullptr ||
        candidatesValue->asArray() == nullptr) {
        return reportError(core::makeError(
            core::ErrorCode::InvalidArgument,
            "scenario assumptions contain no allocation model (budgetMinutes and candidates are required)",
            rest.front()));
    }

    allocation::AllocationProblem problem;
    problem.budget = core::Duration::fromMinutes(*budgetValue->asNumber());
    problem.objectiveId = "scenario-objective";

    std::map<std::string, std::vector<double>> blocks;
    std::map<std::string, double> increments;
    interoperability::JsonValue incrementLimits = interoperability::JsonValue::array();
    for (const auto& element : *candidatesValue->asArray()) {
        const interoperability::JsonValue* id = element.find("id");
        const interoperability::JsonValue* maxMinutes = element.find("maxMinutes");
        const interoperability::JsonValue* blockValues = element.find("blocks");
        if (id == nullptr || id->asString() == nullptr || maxMinutes == nullptr || !maxMinutes->asNumber() ||
            blockValues == nullptr || blockValues->asArray() == nullptr) {
            return reportError(core::makeError(core::ErrorCode::InvalidArgument,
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
            candidateId, candidateId, "scenario", "",
            core::Duration::fromMinutes(minimum && minimum->asNumber() ? *minimum->asNumber() : 0.0),
            core::Duration::fromMinutes(*maxMinutes->asNumber()), core::Duration::fromMinutes(incrementMinutes),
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
        incrementLimits.push(interoperability::JsonValue::object()
                                 .set("id", candidateId)
                                 .set("increment_minutes", incrementMinutes)
                                 .set("max_minutes", *maxMinutes->asNumber()));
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
    std::string solver = "dynamic-program";
    if (exact.status == core::SolverStatus::NoFeasibleWithinLimit) {
        exact = allocation::solveMarginal(problem, benefit);
        solver = "marginal-heuristic";
    }
    if (exact.status == core::SolverStatus::InvalidInput || exact.status == core::SolverStatus::Infeasible) {
        return reportError(core::makeError(core::ErrorCode::Validation, exact.statusDetail));
    }
    const auto marginal = allocation::solveMarginal(problem, benefit);

    std::vector<std::string> actions;
    for (const auto& entry : exact.entries) {
        actions.push_back(entry.candidateId + " " + formatDuration(entry.allocated));
    }

    if (json) {
        interoperability::JsonValue report = interoperability::JsonValue::object();
        report.set("scenario", scenario.value().name);
        report.set("schema_version", scenario.value().schemaVersion);
        report.set("units", scenario.value().units);
        report.set("objective", problem.objectiveId);
        report.set("solver_status", core::toString(exact.status));
        interoperability::JsonValue entries = interoperability::JsonValue::array();
        for (const auto& entry : exact.entries) {
            entries.push(interoperability::JsonValue::object()
                             .set("id", entry.candidateId)
                             .set("allocated_minutes", entry.allocated.minutes())
                             .set("benefit", entry.benefit));
        }
        report.set("allocations", entries);
        report.set("marginal_objective", marginal.objectiveValue);
        report.set("marginal_status", core::toString(marginal.status));

        interoperability::JsonValue limits = interoperability::JsonValue::object();
        limits.set("budget_minutes", problem.budget.minutes());
        limits.set("candidates", static_cast<std::int64_t>(problem.candidates.size()));
        limits.set("candidate_increments", incrementLimits);
        limits.set("solver_time_limit", interoperability::JsonValue(nullptr));
        report.set("reproducibility",
                   reproducibilityRecord(snapshotHash(interoperability::serializeJson(document.value())),
                                         problem.objectiveId, solver, limits, exact.status, exact.objectiveValue,
                                         actions));
        printJson(report);
        return 0;
    }

    std::cout << "objective=" << exact.objectiveValue << "\n"
              << "solver_status=" << core::toString(exact.status) << "\n";
    for (const auto& entry : exact.entries) {
        std::cout << "  " << entry.candidateId << " allocated=" << formatDuration(entry.allocated)
                  << " benefit=" << entry.benefit << "\n";
    }
    std::cout << "marginal_objective=" << marginal.objectiveValue
              << " marginal_status=" << core::toString(marginal.status) << "\n";
    std::cout << "input_snapshot_hash=" << snapshotHash(interoperability::serializeJson(document.value()))
              << " model_version=" << kAllocationModelVersion << " solver=" << solver << "\n";
    return 0;
}

int runValidatePlan(const std::vector<std::string>& args)
{
    std::vector<std::string> rest = args;
    const bool json = takeJsonFlag(rest);
    if (rest.size() != 1) {
        return usageError("validate-plan expects exactly one plan file");
    }
    const auto document = readJsonFile(rest.front());
    if (!document) {
        return reportError(document.error());
    }
    const auto planDocument = interoperability::PlanDocument::fromJson(document.value());
    if (!planDocument) {
        return reportError(planDocument.error());
    }
    const auto& items = planDocument.value().items;
    if (items.empty()) {
        if (json) {
            interoperability::JsonValue report = interoperability::JsonValue::object();
            report.set("items", 0);
            report.set("sessions", interoperability::JsonValue::array());
            report.set("unallocated", interoperability::JsonValue::array());
            report.set("issues", interoperability::JsonValue::array());
            report.set("check", "ok");
            printJson(report);
            return 0;
        }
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
            plan.unallocated.push_back(
                scheduling::UnallocatedActivity{item.id, item.duration, "no scheduled time in the plan document"});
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

    input.horizon =
        earliest && latest ? core::Interval{*earliest, *latest} : core::Interval{core::Instant{}, core::Instant{}};
    plan.status = core::SolverStatus::FeasibleHeuristic;

    const scheduling::ValidationReport report = scheduling::validatePlan(input, plan);

    if (json) {
        interoperability::JsonValue output = interoperability::JsonValue::object();
        output.set("items", static_cast<std::int64_t>(items.size()));
        interoperability::JsonValue sessions = interoperability::JsonValue::array();
        for (const auto& session : plan.sessions) {
            sessions.push(interoperability::JsonValue::object()
                              .set("id", session.id)
                              .set("activity", session.activityId)
                              .set("from", formatInstant(session.interval.begin()))
                              .set("to", formatInstant(session.interval.end()))
                              .set("minutes", session.effort.minutes()));
        }
        output.set("sessions", sessions);
        interoperability::JsonValue unallocated = interoperability::JsonValue::array();
        for (const auto& entry : plan.unallocated) {
            unallocated.push(interoperability::JsonValue::object()
                                 .set("activity", entry.activityId)
                                 .set("remaining_minutes", entry.remaining.minutes())
                                 .set("reason", entry.reason));
        }
        output.set("unallocated", unallocated);
        interoperability::JsonValue issues = interoperability::JsonValue::array();
        for (const auto& issue : report.issues) {
            const char* severity = issue.severity == scheduling::IssueSeverity::Error     ? "error"
                                   : issue.severity == scheduling::IssueSeverity::Warning ? "warning"
                                                                                          : "info";
            issues.push(interoperability::JsonValue::object()
                            .set("severity", severity)
                            .set("code", issue.code)
                            .set("entity", issue.entityId)
                            .set("message", issue.message));
        }
        output.set("issues", issues);
        output.set("check", report.hasErrors() ? "failed" : "ok");
        printJson(output);
        return report.hasErrors() ? 1 : 0;
    }

    std::cout << "items=" << items.size() << "\n"
              << "sessions=" << plan.sessions.size() << "\n"
              << "unallocated=" << plan.unallocated.size() << "\n";
    for (const auto& session : plan.sessions) {
        std::cout << "session=" << session.id << " from=" << formatInstant(session.interval.begin())
                  << " to=" << formatInstant(session.interval.end()) << "\n";
    }
    for (const auto& issue : report.issues) {
        const char* severity = issue.severity == scheduling::IssueSeverity::Error     ? "error"
                               : issue.severity == scheduling::IssueSeverity::Warning ? "warning"
                                                                                      : "info";
        std::cout << severity << " code=" << issue.code << " entity=" << issue.entityId << " message=" << issue.message
                  << "\n";
    }
    std::cout << "check=" << (report.hasErrors() ? "failed" : "ok") << "\n";
    return report.hasErrors() ? 1 : 0;
}

int runBenchmark(const std::vector<std::string>& args)
{
    std::vector<std::string> rest = args;
    const bool json = takeJsonFlag(rest);
    if (rest.size() != 1) {
        return usageError("benchmark expects exactly one fixture name");
    }
    const std::string name = rest.front();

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

    interoperability::JsonValue reports = interoperability::JsonValue::array();
    for (const auto& fixture : fixtures) {
        if (!json) {
            std::cout << "fixture=" << fixture.name << " repetitions=" << fixture.repetitions << "\n";
        }
        const allocation::AllocationResult greedy = allocation::solveMarginal(fixture.problem, fixture.benefit);
        const Measurement greedyMeasurement = measure(
            "greedy", fixture.repetitions, [&] { return allocation::solveMarginal(fixture.problem, fixture.benefit); },
            greedy, !json);
        const allocation::AllocationResult exact = allocation::solveDynamicProgram(fixture.problem, fixture.benefit);
        const Measurement exactMeasurement = measure(
            "dp", fixture.repetitions,
            [&] { return allocation::solveDynamicProgram(fixture.problem, fixture.benefit); }, exact, !json);
        if (json) {
            interoperability::JsonValue report = interoperability::JsonValue::object();
            report.set("fixture", fixture.name);
            report.set("repetitions", fixture.repetitions);
            report.set("candidates", static_cast<std::int64_t>(fixture.problem.candidates.size()));
            report.set("budget_minutes", fixture.problem.budget.minutes());
            report.set("objective", fixture.problem.objectiveId);
            report.set("model_version", kAllocationModelVersion);
            report.set("input_snapshot_hash",
                       snapshotHash(fixture.name + ":" + std::to_string(fixture.problem.candidates.size()) + ":" +
                                    std::to_string(fixture.problem.budget.seconds())));
            report.set("limits", interoperability::JsonValue::object()
                                     .set("repetitions", fixture.repetitions)
                                     .set("dp_max_states", static_cast<std::int64_t>(2'000'000))
                                     .set("solver_time_limit", interoperability::JsonValue(nullptr)));
            interoperability::JsonValue results = interoperability::JsonValue::array();
            for (const Measurement& measurement : {greedyMeasurement, exactMeasurement}) {
                results.push(interoperability::JsonValue::object()
                                 .set("solver", measurement.label)
                                 .set("best_ms", measurement.bestMs)
                                 .set("objective", measurement.objective)
                                 .set("status", core::toString(measurement.status)));
            }
            report.set("results", results);
            reports.push(report);
        }
    }
    if (json) {
        interoperability::JsonValue output = interoperability::JsonValue::object();
        output.set("fixtures", reports);
        printJson(output);
    }
    return 0;
}

int runInspectProfile(const std::vector<std::string>& args)
{
    std::vector<std::string> rest = args;
    const bool json = takeJsonFlag(rest);
    if (rest.size() != 1) {
        return usageError("inspect-profile expects exactly one profile file");
    }
    const auto document = readJsonFile(rest.front());
    if (!document) {
        return reportError(document.error());
    }
    const auto profileDocument = interoperability::ProfileDocument::fromJson(document.value());
    if (!profileDocument) {
        return reportError(profileDocument.error());
    }
    const auto& profile = profileDocument.value();
    if (!json) {
        std::cout << "display_name=" << profile.displayName << "\n"
                  << "schema_version=" << profile.schemaVersion << "\n"
                  << "units=" << profile.units << "\n";
        if (!profile.timeZone.empty()) {
            std::cout << "time_zone=" << profile.timeZone << "\n";
        }
        std::cout << "preferences=" << interoperability::serializeJson(profile.preferences) << "\n";
    }

    interoperability::JsonValue report = interoperability::JsonValue::object();
    report.set("display_name", profile.displayName);
    report.set("schema_version", profile.schemaVersion);
    report.set("units", profile.units);
    report.set("time_zone", profile.timeZone);
    report.set("preferences", profile.preferences);

    const interoperability::JsonValue* preset = profile.preferences.find("presetId");
    if (preset == nullptr || preset->asString() == nullptr) {
        report.set("preset", "none");
        if (json) {
            printJson(report);
        } else {
            std::cout << "preset=none\n";
        }
        return 0;
    }
    const auto& registry = responsibilities::TypeRegistry::builtIn();
    const auto* definition = registry.find(*preset->asString());
    if (definition == nullptr) {
        report.set("preset", *preset->asString());
        report.set("resolved", false);
        if (json) {
            printJson(report);
        } else {
            std::cout << "preset=" << *preset->asString() << " resolved=no\n";
        }
        return 1;
    }
    report.set("preset", definition->id);
    report.set("resolved", true);
    report.set("name", definition->displayName);
    report.set("category", definition->category);
    report.set("version", definition->version);
    interoperability::JsonValue fields = interoperability::JsonValue::array();
    for (const auto& field : definition->fields) {
        fields.push(interoperability::JsonValue::object()
                        .set("id", field.id)
                        .set("type", responsibilities::toString(field.valueType))
                        .set("label", field.label)
                        .set("required", field.required)
                        .set("advanced", field.advanced)
                        .set("section", field.section));
    }
    report.set("fields", fields);
    interoperability::JsonValue models = interoperability::JsonValue::array();
    for (const auto& binding : definition->modelBindings) {
        models.push(binding);
    }
    report.set("models", models);

    if (json) {
        printJson(report);
        return 0;
    }
    std::cout << "preset=" << definition->id << " name=" << definition->displayName
              << " category=" << definition->category << " version=" << definition->version << "\n";
    for (const auto& field : definition->fields) {
        std::cout << "  field=" << field.id << " type=" << responsibilities::toString(field.valueType) << " label=\""
                  << field.label << "\"" << (field.required ? " required" : "") << (field.advanced ? " advanced" : "")
                  << " section=" << field.section << "\n";
    }
    for (const auto& binding : definition->modelBindings) {
        std::cout << "  model=" << binding << "\n";
    }
    return 0;
}

int runListPresets(const std::vector<std::string>& args)
{
    std::vector<std::string> rest = args;
    const bool json = takeJsonFlag(rest);
    if (!rest.empty()) {
        return usageError("list-presets takes no arguments");
    }
    const auto& registry = responsibilities::TypeRegistry::builtIn();
    interoperability::JsonValue groups = interoperability::JsonValue::array();
    for (const auto& group : registry.groups()) {
        interoperability::JsonValue presets = interoperability::JsonValue::array();
        if (!json) {
            std::cout << "group=" << group.id << " name=\"" << group.displayName
                      << "\" category=" << responsibilities::toString(group.category) << "\n";
        }
        for (const auto& id : group.presetIds) {
            const auto* preset = registry.find(id);
            const std::string name = preset != nullptr ? preset->displayName : id;
            if (!json) {
                std::cout << "  preset=" << id << " name=\"" << name << "\""
                          << " fields=" << (preset != nullptr ? preset->fields.size() : 0)
                          << " models=" << (preset != nullptr ? preset->modelBindings.size() : 0) << "\n";
            }
            presets.push(
                interoperability::JsonValue::object()
                    .set("id", id)
                    .set("name", name)
                    .set("fields", static_cast<std::int64_t>(preset != nullptr ? preset->fields.size() : 0))
                    .set("models", static_cast<std::int64_t>(preset != nullptr ? preset->modelBindings.size() : 0)));
        }
        groups.push(interoperability::JsonValue::object()
                        .set("id", group.id)
                        .set("name", group.displayName)
                        .set("category", responsibilities::toString(group.category))
                        .set("presets", presets));
    }
    if (json) {
        interoperability::JsonValue report = interoperability::JsonValue::object();
        report.set("groups", groups);
        report.set("total", static_cast<std::int64_t>(registry.size()));
        printJson(report);
        return 0;
    }
    std::cout << "total=" << registry.size() << "\n";
    return 0;
}

int runCreateDatabase(const std::vector<std::string>& args)
{
    std::vector<std::string> rest = args;
    const bool json = takeJsonFlag(rest);
    if (rest.size() != 1) {
        return usageError("create-database expects exactly one path");
    }
    const auto status = persistence::createNewDatabase(rest.front());
    if (!status) {
        return reportError(status.error());
    }
    if (json) {
        interoperability::JsonValue report = interoperability::JsonValue::object();
        report.set("created", rest.front());
        printJson(report);
        return 0;
    }
    std::cout << "created=" << rest.front() << "\n";
    return 0;
}

namespace {

std::string recurrenceIdOf(const interoperability::IcsEvent& event)
{
    return event.recurrenceId ? event.recurrenceId->property.value : std::string{};
}

std::string externalIdentityKey(const std::string& uid, const std::string& recurrenceId)
{
    return uid + '\x1f' + recurrenceId;
}

// Resolves an ICS event to a stored interval. All-day values carry no instant
// by design and are stored at UTC midnight; timed values without a resolvable
// zone are rejected rather than silently reinterpreted.
std::optional<std::pair<core::Instant, core::Instant>> eventInterval(const interoperability::IcsEvent& event,
                                                                     bool& unresolved)
{
    unresolved = false;
    std::optional<core::Instant> start = event.start.instant;
    std::optional<core::Instant> end;
    if (!start) {
        if (!event.start.dateOnly) {
            unresolved = true;
            return std::nullopt;
        }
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
    return std::pair{*start, *end};
}

void applyEvent(persistence::CalendarEventRecord& record, const interoperability::IcsEvent& event, core::Instant start,
                core::Instant end, const std::string& source)
{
    record.title = event.summary.empty() ? "(untitled event)" : event.summary;
    record.description = event.description;
    record.startsAt = start;
    record.endsAt = end;
    record.allDay = event.start.dateOnly;
    record.location = event.location;
    record.status = event.status.empty() ? "confirmed" : event.status;
    record.externalUid = event.uid;
    record.externalRecurrenceId = recurrenceIdOf(event);
    record.externalSequence = event.sequence;
    record.externalLastModified = event.lastModified;
    record.externalDtstamp = event.dtstamp;
    record.externalSource = event.source.empty() ? source : event.source;
}

} // namespace

int runImportIcs(const std::vector<std::string>& args)
{
    std::vector<std::string> rest = args;
    const bool json = takeJsonFlag(rest);
    if (rest.size() != 2) {
        return usageError("import-ics expects <ics-file> <database>");
    }
    const auto text = readTextFile(rest[0]);
    if (!text) {
        return reportError(text.error());
    }

    interoperability::IcsImportOptions options;
    // No time-zone database is available here: TZID values are reported rather
    // than silently reinterpreted as UTC. Floating times are declared UTC.
    options.floatingTimeZone = "UTC";
    options.sourceName = rest[0];
    const auto imported = interoperability::importIcs(text.value(), options);
    if (!imported) {
        return reportError(imported.error());
    }

    const auto status = persistence::inspectDatabase(rest[1]);
    if (!status) {
        return reportError(status.error());
    }
    if (status.value().kind != persistence::DatabaseKind::CurrentEquilorien) {
        std::cerr << "error: not a current Equilorien database: " << persistence::toString(status.value().kind) << "\n";
        return 1;
    }

    auto connection = persistence::Connection::open(rest[1], persistence::OpenMode::ReadWrite);
    if (!connection) {
        return reportError(connection.error());
    }
    const auto calendar = persistence::defaultCalendarId(connection.value(), true);
    if (!calendar) {
        return reportError(calendar.error());
    }
    persistence::CalendarEventRepository repository(connection.value());

    // Identity is (UID, RECURRENCE-ID), not title and interval. Load what is
    // already stored so a repeated import reconciles instead of duplicating.
    const core::Instant rangeStart(std::chrono::seconds(0));
    const core::Instant rangeEnd(std::chrono::seconds(7258118400LL)); // 2200-01-01
    auto existingPage = repository.listInRange(rangeStart, rangeEnd, 1000000, 0);
    if (!existingPage) {
        return reportError(existingPage.error());
    }
    std::vector<interoperability::IcsExistingRecord> existing;
    std::map<std::string, persistence::CalendarEventRecord> byIdentity;
    for (const auto& record : existingPage.value().items) {
        if (record.externalUid.empty()) {
            continue;
        }
        interoperability::IcsExistingRecord known;
        known.uid = record.externalUid;
        known.sequence = record.externalSequence;
        known.lastModified = record.externalLastModified;
        known.dtstamp = record.externalDtstamp;
        known.source = record.externalSource;
        known.recurrenceId = record.externalRecurrenceId;
        existing.push_back(std::move(known));
        byIdentity.emplace(externalIdentityKey(record.externalUid, record.externalRecurrenceId), record);
    }

    const auto reconciled = interoperability::reconcileIcs(imported.value().events, existing);

    auto transaction = persistence::Transaction::begin(connection.value());
    if (!transaction) {
        return reportError(transaction.error());
    }

    int created = 0;
    int updated = 0;
    int skipped = 0;
    int unresolved = 0;
    int adopted = 0;
    for (const auto& item : reconciled) {
        const auto& event = item.event;
        bool unresolvedTime = false;
        const auto interval = eventInterval(event, unresolvedTime);
        if (!interval) {
            ++unresolved;
            continue;
        }
        const auto [start, end] = *interval;

        if (item.action == interoperability::IcsReconcileAction::Skip) {
            ++skipped;
            continue;
        }

        if (item.action == interoperability::IcsReconcileAction::Update) {
            const auto found = byIdentity.find(externalIdentityKey(event.uid, recurrenceIdOf(event)));
            if (found == byIdentity.end()) {
                ++skipped;
                continue;
            }
            persistence::CalendarEventRecord record = found->second;
            applyEvent(record, event, start, end, options.sourceName);
            const auto result = repository.update(record);
            if (!result) {
                return reportError(result.error());
            }
            ++updated;
            continue;
        }

        // Create. Before inserting, adopt a legacy row (imported before
        // identity existed) that has the same title and interval, so upgrading
        // does not duplicate the user's calendar.
        bool adoptedExisting = false;
        if (!event.uid.empty()) {
            for (auto& record : existingPage.value().items) {
                if (!record.externalUid.empty()) {
                    continue;
                }
                if (record.title == (event.summary.empty() ? "(untitled event)" : event.summary) &&
                    record.startsAt == start && record.endsAt == end) {
                    applyEvent(record, event, start, end, options.sourceName);
                    const auto result = repository.update(record);
                    if (!result) {
                        return reportError(result.error());
                    }
                    adoptedExisting = true;
                    ++adopted;
                    break;
                }
            }
        }
        if (adoptedExisting) {
            continue;
        }

        // Without a UID the event has no external identity; an identical title
        // and interval is still treated as the same event.
        if (event.uid.empty()) {
            bool duplicate = false;
            for (const auto& record : existingPage.value().items) {
                if (record.title == (event.summary.empty() ? "(untitled event)" : event.summary) &&
                    record.startsAt == start && record.endsAt == end) {
                    duplicate = true;
                    break;
                }
            }
            if (duplicate) {
                ++skipped;
                continue;
            }
        }

        persistence::CalendarEventRecord record;
        record.calendarId = calendar.value();
        applyEvent(record, event, start, end, options.sourceName);
        const auto inserted = repository.insert(record);
        if (!inserted) {
            return reportError(inserted.error());
        }
        ++created;
    }

    if (const auto committed = transaction.value().commit(); !committed) {
        return reportError(committed.error());
    }

    if (json) {
        interoperability::JsonValue report = interoperability::JsonValue::object();
        report.set("events", static_cast<std::int64_t>(imported.value().events.size()));
        report.set("created", created);
        report.set("updated", updated);
        report.set("adopted", adopted);
        report.set("skipped", skipped);
        report.set("unresolved", unresolved);
        interoperability::JsonValue diagnostics = interoperability::JsonValue::array();
        for (const auto& diagnostic : imported.value().diagnostics) {
            diagnostics.push(
                interoperability::JsonValue::object()
                    .set("severity",
                         diagnostic.severity == interoperability::IcsDiagnostic::Severity::Error ? "error" : "warning")
                    .set("context", diagnostic.context)
                    .set("message", diagnostic.message));
        }
        report.set("diagnostics", diagnostics);
        printJson(report);
        return 0;
    }

    std::cout << "events=" << imported.value().events.size() << " created=" << created << " updated=" << updated
              << " adopted=" << adopted << " skipped=" << skipped << " unresolved=" << unresolved << "\n";
    for (const auto& diagnostic : imported.value().diagnostics) {
        std::cout << (diagnostic.severity == interoperability::IcsDiagnostic::Severity::Error ? "error " : "warning ")
                  << diagnostic.context << ": " << diagnostic.message << "\n";
    }
    return 0;
}

int runExportIcs(const std::vector<std::string>& args)
{
    std::vector<std::string> rest = args;
    const bool json = takeJsonFlag(rest);
    if (rest.size() != 2) {
        return usageError("export-ics expects <database> <ics-file>");
    }
    const auto status = persistence::inspectDatabase(rest[0]);
    if (!status) {
        return reportError(status.error());
    }
    if (status.value().kind != persistence::DatabaseKind::CurrentEquilorien) {
        std::cerr << "error: not a current Equilorien database: " << persistence::toString(status.value().kind) << "\n";
        return 1;
    }
    auto connection = persistence::Connection::open(rest[0], persistence::OpenMode::ReadOnly);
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
        event.uid = record.externalUid.empty() ? record.id : record.externalUid;
        event.sequence = record.externalSequence;
        event.summary = record.title;
        event.description = record.description;
        event.location = record.location;
        event.status = record.status;
        event.lastModified = record.externalLastModified;
        event.dtstamp =
            record.externalDtstamp.empty() ? interoperability::formatIcsUtc(record.updatedAt) : record.externalDtstamp;
        event.source = record.externalSource;
        if (!record.externalRecurrenceId.empty()) {
            interoperability::IcsRecurrenceDate recurrenceId;
            recurrenceId.property.name = "RECURRENCE-ID";
            recurrenceId.property.value = record.externalRecurrenceId;
            event.recurrenceId = recurrenceId;
        }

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
    std::ofstream output(rest[1], std::ios::binary);
    if (!output) {
        return reportError(core::makeError(core::ErrorCode::Io, "cannot open output file", rest[1]));
    }
    output << text;
    if (!output) {
        return reportError(core::makeError(core::ErrorCode::Io, "write failed", rest[1]));
    }
    if (json) {
        interoperability::JsonValue report = interoperability::JsonValue::object();
        report.set("exported", static_cast<std::int64_t>(events.size()));
        report.set("path", rest[1]);
        printJson(report);
        return 0;
    }
    std::cout << "exported=" << events.size() << " path=" << rest[1] << "\n";
    return 0;
}

int runPrepareTransfer(const std::vector<std::string>& args)
{
    std::vector<std::string> rest = args;
    const bool json = takeJsonFlag(rest);
    if (rest.size() != 2) {
        return usageError("prepare-transfer expects <database> <destination>");
    }
    const auto package = persistence::prepareForTransfer(rest[0], rest[1]);
    if (!package) {
        return reportError(package.error());
    }
    const auto attachments = persistence::checkAttachments(rest[0]);
    const std::size_t externalAttachments = attachments.hasValue() ? attachments.value().externalCount : 0;
    if (json) {
        interoperability::JsonValue report = interoperability::JsonValue::object();
        report.set("source", rest[0]);
        report.set("destination", package.value().path);
        report.set("kind", persistence::toString(package.value().status.kind));
        report.set("application_id", static_cast<std::int64_t>(package.value().status.applicationId));
        report.set("user_version", package.value().status.userVersion);
        report.set("integrity_checked", package.value().status.integrityChecked);
        report.set("integrity_ok", package.value().status.integrityOk);
        report.set("external_attachments", static_cast<std::int64_t>(externalAttachments));
        if (externalAttachments > 0) {
            report.set("attachments_warning",
                       "the database copy omits external attachments; use export-package to include them");
        }
        printJson(report);
        return 0;
    }
    std::cout << "prepared=" << package.value().path << " kind=" << persistence::toString(package.value().status.kind)
              << " application_id=" << package.value().status.applicationId
              << " user_version=" << package.value().status.userVersion
              << " integrity=" << (package.value().status.integrityOk ? "ok" : "failed") << "\n";
    if (externalAttachments > 0) {
        std::cerr << "warning: " << externalAttachments
                  << " external attachment(s) are not part of the database copy; use export-package to include them\n";
    }
    return package.value().status.integrityOk ? 0 : 1;
}

int runAttachmentsCheck(const std::vector<std::string>& args)
{
    std::vector<std::string> rest = args;
    const bool json = takeJsonFlag(rest);
    if (rest.size() != 1) {
        return usageError("attachments-check expects exactly one database path");
    }
    const auto report = persistence::checkAttachments(rest.front());
    if (!report) {
        return reportError(report.error());
    }
    const auto& value = report.value();
    if (json) {
        interoperability::JsonValue document = interoperability::JsonValue::object();
        document.set("database", rest.front());
        document.set("attachments", static_cast<std::int64_t>(value.entries.size()));
        document.set("external", static_cast<std::int64_t>(value.externalCount));
        document.set("embedded", static_cast<std::int64_t>(value.embeddedCount));
        document.set("missing", static_cast<std::int64_t>(value.missingCount));
        document.set("moving_database_only_would_omit", value.movingDatabaseOnlyWouldOmit);
        interoperability::JsonValue entries = interoperability::JsonValue::array();
        for (const auto& entry : value.entries) {
            const char* status = entry.status == persistence::AttachmentFileStatus::Present    ? "present"
                                 : entry.status == persistence::AttachmentFileStatus::Embedded ? "embedded"
                                                                                               : "missing";
            entries.push(interoperability::JsonValue::object()
                             .set("id", entry.attachmentId)
                             .set("responsibility", entry.responsibilityId)
                             .set("fileName", entry.fileName)
                             .set("reference", entry.reference)
                             .set("resolvedPath", entry.resolvedPath)
                             .set("status", status));
        }
        document.set("entries", entries);
        printJson(document);
        return value.ok() ? 0 : 1;
    }
    for (const auto& entry : value.entries) {
        const char* status = entry.status == persistence::AttachmentFileStatus::Present    ? "present"
                             : entry.status == persistence::AttachmentFileStatus::Embedded ? "embedded"
                                                                                           : "missing";
        std::cout << status << " " << entry.fileName << " ref=" << entry.reference;
        if (!entry.resolvedPath.empty()) {
            std::cout << " path=" << entry.resolvedPath;
        }
        std::cout << "\n";
    }
    std::cout << "attachments=" << value.entries.size() << " external=" << value.externalCount
              << " embedded=" << value.embeddedCount << " missing=" << value.missingCount << "\n";
    if (value.movingDatabaseOnlyWouldOmit) {
        std::cerr << "warning: some external attachments live outside the database directory; "
                     "moving only the database would omit them (use export-package)\n";
    }
    return value.ok() ? 0 : 1;
}

int runAttachmentsRelocate(const std::vector<std::string>& args)
{
    std::vector<std::string> rest = args;
    const bool json = takeJsonFlag(rest);
    bool copy = false;
    rest.erase(std::remove_if(rest.begin(), rest.end(),
                              [&copy](const std::string& value) {
                                  if (value == "--copy") {
                                      copy = true;
                                      return true;
                                  }
                                  return false;
                              }),
               rest.end());
    if (rest.size() != 3) {
        return usageError("attachments-relocate expects <database> <source-root> <destination-root> [--copy]");
    }
    const auto result = persistence::relocateAttachments(rest[0], rest[1], rest[2], copy);
    if (!result) {
        return reportError(result.error());
    }
    if (json) {
        interoperability::JsonValue report = interoperability::JsonValue::object();
        report.set("moved", static_cast<std::int64_t>(result.value().movedFiles));
        report.set("rewritten", static_cast<std::int64_t>(result.value().rewrittenReferences));
        report.set("copied", copy);
        interoperability::JsonValue missing = interoperability::JsonValue::array();
        for (const auto& reference : result.value().missing) {
            missing.push(reference);
        }
        report.set("missing", missing);
        printJson(report);
        return result.value().missing.empty() ? 0 : 1;
    }
    std::cout << (copy ? "copied=" : "moved=") << result.value().movedFiles
              << " rewritten=" << result.value().rewrittenReferences << " missing=" << result.value().missing.size()
              << "\n";
    for (const auto& reference : result.value().missing) {
        std::cerr << "warning: attachment file not found: " << reference << "\n";
    }
    return result.value().missing.empty() ? 0 : 1;
}

int runExportPackage(const std::vector<std::string>& args)
{
    std::vector<std::string> rest = args;
    const bool json = takeJsonFlag(rest);
    if (rest.size() != 2) {
        return usageError("export-package expects <database> <destination-directory>");
    }
    const auto result = persistence::exportPackage(rest[0], rest[1]);
    if (!result) {
        return reportError(result.error());
    }
    if (json) {
        interoperability::JsonValue report = interoperability::JsonValue::object();
        report.set("database", result.value().databasePath);
        report.set("manifest", result.value().manifestPath);
        report.set("attachments", static_cast<std::int64_t>(result.value().attachments.size()));
        report.set("missing", static_cast<std::int64_t>(result.value().missingCount));
        printJson(report);
        return result.value().missingCount == 0 ? 0 : 1;
    }
    std::cout << "package=" << rest[1] << " database=" << result.value().databasePath
              << " manifest=" << result.value().manifestPath << " attachments=" << result.value().attachments.size()
              << " missing=" << result.value().missingCount << "\n";
    return result.value().missingCount == 0 ? 0 : 1;
}

namespace {

std::optional<interoperability::CsvRecordKind> parseRecordKind(const std::string& name)
{
    if (name == "responsibility" || name == "responsibilities") {
        return interoperability::CsvRecordKind::Responsibility;
    }
    if (name == "participant" || name == "participants") {
        return interoperability::CsvRecordKind::Participant;
    }
    if (name == "availability") {
        return interoperability::CsvRecordKind::Availability;
    }
    if (name == "grade-record" || name == "grade-records" || name == "grades") {
        return interoperability::CsvRecordKind::GradeRecord;
    }
    return std::nullopt;
}

std::string formatIsoInstant(core::Instant instant)
{
    const std::int64_t seconds = instant.time_since_epoch().count();
    const std::int64_t days = core::floorDiv(seconds, 86400);
    const std::int64_t remainder = seconds - days * 86400;
    const core::LocalDate date = core::LocalDate::fromEpochDays(days);
    char buffer[48];
    std::snprintf(buffer, sizeof(buffer), "%sT%02d:%02d:%02dZ", date.toIsoString().c_str(),
                  static_cast<int>(remainder / 3600), static_cast<int>((remainder % 3600) / 60),
                  static_cast<int>(remainder % 60));
    return buffer;
}

std::optional<core::Instant> parseIsoInstant(const std::string& text)
{
    if (text.empty()) {
        return std::nullopt;
    }
    std::string value = text;
    if (value.back() == 'Z' || value.back() == 'z') {
        value.pop_back();
    }
    const std::size_t separator = value.find_first_of("T ");
    if (separator == std::string::npos) {
        return std::nullopt;
    }
    const auto date = core::LocalDate::parseIso(value.substr(0, separator));
    if (!date) {
        return std::nullopt;
    }
    const std::string timeText = value.substr(separator + 1);
    int parts[3] = {0, 0, 0};
    std::size_t part = 0;
    std::size_t begin = 0;
    while (begin <= timeText.size() && part < 3) {
        const std::size_t colon = timeText.find(':', begin);
        const std::string piece =
            timeText.substr(begin, colon == std::string::npos ? std::string::npos : colon - begin);
        if (piece.size() != 2 || !std::isdigit(static_cast<unsigned char>(piece[0])) ||
            !std::isdigit(static_cast<unsigned char>(piece[1]))) {
            return std::nullopt;
        }
        parts[part++] = (piece[0] - '0') * 10 + (piece[1] - '0');
        if (colon == std::string::npos) {
            break;
        }
        begin = colon + 1;
    }
    if (parts[0] > 23 || parts[1] > 59 || parts[2] > 59) {
        return std::nullopt;
    }
    return core::Instant(
        std::chrono::seconds(date->toEpochDays() * 86400 + parts[0] * 3600 + parts[1] * 60 + parts[2]));
}

std::optional<double> parseDoubleText(const std::string& text)
{
    if (text.empty()) {
        return std::nullopt;
    }
    char* end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    if (end == nullptr || *end != '\0') {
        return std::nullopt;
    }
    return value;
}

std::string fieldValue(const interoperability::CsvRecordFields& fields, const std::string& name)
{
    for (const auto& field : fields) {
        if (field.first == name) {
            return field.second;
        }
    }
    return {};
}

core::Status applyCsvRecord(persistence::Connection& connection, interoperability::CsvRecordKind kind,
                            const interoperability::CsvRecordFields& fields)
{
    const auto text = [&fields](const std::string& name) { return fieldValue(fields, name); };
    const auto optionalText = [&text](const std::string& name) -> std::optional<std::string> {
        const std::string value = text(name);
        return value.empty() ? std::nullopt : std::optional<std::string>(value);
    };

    switch (kind) {
    case interoperability::CsvRecordKind::Responsibility: {
        persistence::ResponsibilityRecord record;
        record.id = text("id");
        record.title = text("title");
        if (const std::string status = text("status"); !status.empty()) {
            record.status = status;
        }
        if (const auto deadline = parseIsoInstant(text("deadline"))) {
            record.deadline = deadline;
        }
        record.description = text("description");
        record.notes = text("notes");
        persistence::ResponsibilityRepository repository(connection);
        auto inserted = repository.insert(record);
        return inserted ? core::Status{} : inserted.error();
    }
    case interoperability::CsvRecordKind::Participant: {
        persistence::ParticipantRecord record;
        record.id = text("id");
        record.name = text("name");
        record.email = text("email");
        if (const std::string zone = text("timeZone"); !zone.empty()) {
            record.timeZone = zone;
        }
        persistence::ParticipantRepository repository(connection);
        auto inserted = repository.insert(record);
        return inserted ? core::Status{} : inserted.error();
    }
    case interoperability::CsvRecordKind::Availability: {
        persistence::ParticipantAvailabilityRecord record;
        record.id = text("id");
        record.participantId = text("participantId");
        const auto start = parseIsoInstant(text("startsAt"));
        const auto end = parseIsoInstant(text("endsAt"));
        if (!start || !end) {
            return core::makeError(core::ErrorCode::Validation, "availability needs valid start and end instants");
        }
        record.startsAt = *start;
        record.endsAt = *end;
        if (const std::string status = text("status"); !status.empty()) {
            record.status = status;
        }
        if (const std::string source = text("source"); !source.empty()) {
            record.source = source;
        }
        if (const std::string privacy = text("privacy"); !privacy.empty()) {
            record.privacy = privacy;
        }
        persistence::ParticipantAvailabilityRepository repository(connection);
        auto inserted = repository.insert(record);
        return inserted ? core::Status{} : inserted.error();
    }
    case interoperability::CsvRecordKind::GradeRecord: {
        persistence::GradeRecordRecord record;
        record.id = text("id");
        record.courseId = text("courseId");
        record.assessmentId = optionalText("assessmentId");
        record.pointsEarned = parseDoubleText(text("pointsEarned")).value_or(0.0);
        record.pointsPossible = parseDoubleText(text("pointsPossible")).value_or(0.0);
        record.percentage = parseDoubleText(text("percentage"));
        record.letterGrade = text("letterGrade");
        if (const auto recordedAt = parseIsoInstant(text("recordedAt"))) {
            record.recordedAt = *recordedAt;
        }
        record.exempt = text("exempt") == "true";
        record.extraCredit = text("extraCredit") == "true";
        persistence::GradeRecordRepository repository(connection);
        auto inserted = repository.insert(record);
        return inserted ? core::Status{} : inserted.error();
    }
    case interoperability::CsvRecordKind::Assessment: {
        persistence::AssessmentRecord record;
        record.id = text("id");
        record.courseId = text("courseId");
        record.title = text("title");
        if (const std::string kindText = text("kind"); !kindText.empty()) {
            record.kind = kindText;
        }
        record.classification = text("classification");
        record.category = text("category");
        if (const auto due = parseIsoInstant(text("dueAt"))) {
            record.dueAt = due;
        }
        record.maxPoints = parseDoubleText(text("maxPoints"));
        record.weight = parseDoubleText(text("weight")).value_or(0.0);
        record.preparedness = parseDoubleText(text("preparedness"));
        record.expectedPercentage = parseDoubleText(text("expectedPercentage"));
        record.targetPercentage = parseDoubleText(text("targetPercentage"));
        record.ceilingPercentage = parseDoubleText(text("ceilingPercentage"));
        record.preparationMinutes =
            static_cast<std::int64_t>(parseDoubleText(text("preparationMinutes")).value_or(0.0));
        record.extraCredit = text("extraCredit") == "true";
        record.recordedScore = parseDoubleText(text("recordedScore"));
        persistence::AssessmentRepository repository(connection);
        auto inserted = repository.insert(record);
        return inserted ? core::Status{} : inserted.error();
    }
    case interoperability::CsvRecordKind::CalendarEntry: {
        const auto start = parseIsoInstant(text("startsAt"));
        const auto end = parseIsoInstant(text("endsAt"));
        if (!start || !end) {
            return core::makeError(core::ErrorCode::Validation, "calendar entry needs valid start and end instants");
        }
        persistence::CalendarEventRecord record;
        record.id = text("id");
        record.title = text("title");
        if (const std::string calendar = text("calendarId"); !calendar.empty()) {
            record.calendarId = calendar;
        } else {
            const auto defaultCalendar = persistence::defaultCalendarId(connection, true);
            if (!defaultCalendar) {
                return defaultCalendar.error();
            }
            record.calendarId = defaultCalendar.value();
        }
        record.startsAt = *start;
        record.endsAt = *end;
        record.allDay = text("allDay") == "true";
        record.location = text("location");
        if (const std::string status = text("status"); !status.empty()) {
            record.status = status;
        }
        persistence::CalendarEventRepository repository(connection);
        auto inserted = repository.insert(record);
        return inserted ? core::Status{} : inserted.error();
    }
    case interoperability::CsvRecordKind::Resource: {
        persistence::ResourceRecord record;
        record.id = text("id");
        record.name = text("name");
        record.capacity = static_cast<int>(parseDoubleText(text("capacity")).value_or(1.0));
        record.location = text("location");
        record.features = text("features");
        record.setupMinutes = static_cast<int>(parseDoubleText(text("setupMinutes")).value_or(0.0));
        persistence::ResourceRepository repository(connection);
        auto inserted = repository.insert(record);
        return inserted ? core::Status{} : inserted.error();
    }
    case interoperability::CsvRecordKind::HistoricalSession: {
        const auto start = parseIsoInstant(text("startedAt"));
        if (!start) {
            return core::makeError(core::ErrorCode::Validation, "session needs a valid start instant");
        }
        persistence::ActualSessionRecord record;
        record.id = text("id");
        record.responsibilityId = text("responsibilityId");
        record.startedAt = *start;
        if (const auto end = parseIsoInstant(text("endedAt"))) {
            record.endedAt = end;
        }
        record.minutes = static_cast<std::int64_t>(parseDoubleText(text("minutes")).value_or(0.0));
        record.progressFraction = parseDoubleText(text("progressFraction")).value_or(0.0);
        record.outcome = text("outcome");
        persistence::ActualSessionRepository repository(connection);
        auto inserted = repository.insert(record);
        return inserted ? core::Status{} : inserted.error();
    }
    }
    return core::makeError(core::ErrorCode::Internal, "unknown record kind");
}

void printRowIssues(const interoperability::CsvRecordPreview& preview)
{
    for (const auto& row : preview.rows) {
        for (const auto& issue : row.issues) {
            std::cerr << "row " << issue.rowNumber << " " << issue.field << ": " << issue.message << "\n";
        }
    }
}

core::Result<std::vector<interoperability::CsvRecordFields>> existingCsvRecords(persistence::Connection& connection,
                                                                                interoperability::CsvRecordKind kind)
{
    std::vector<interoperability::CsvRecordFields> records;
    const core::Instant from(std::chrono::seconds(0));
    const core::Instant to(std::chrono::seconds(7258118400LL));
    switch (kind) {
    case interoperability::CsvRecordKind::Responsibility: {
        persistence::ResponsibilityRepository repository(connection);
        const auto page = repository.list({}, 100000, 0);
        if (!page) {
            return page.error();
        }
        for (const auto& record : page.value().items) {
            records.push_back({{"title", record.title}});
        }
        break;
    }
    case interoperability::CsvRecordKind::Participant: {
        persistence::ParticipantRepository repository(connection);
        const auto listed = repository.list();
        if (!listed) {
            return listed.error();
        }
        for (const auto& record : listed.value()) {
            records.push_back({{"name", record.name}, {"email", record.email}});
        }
        break;
    }
    case interoperability::CsvRecordKind::Availability: {
        persistence::ParticipantAvailabilityRepository repository(connection);
        const auto listed = repository.listOverlapping(from, to);
        if (!listed) {
            return listed.error();
        }
        for (const auto& record : listed.value()) {
            records.push_back({{"participantId", record.participantId},
                               {"startsAt", formatIsoInstant(record.startsAt)},
                               {"endsAt", formatIsoInstant(record.endsAt)}});
        }
        break;
    }
    case interoperability::CsvRecordKind::GradeRecord: {
        persistence::GradeRecordRepository repository(connection);
        const auto listed = repository.listAll();
        if (!listed) {
            return listed.error();
        }
        for (const auto& record : listed.value()) {
            records.push_back({{"courseId", record.courseId},
                               {"assessmentId", record.assessmentId.value_or("")},
                               {"recordedAt", formatIsoInstant(record.recordedAt)}});
        }
        break;
    }
    case interoperability::CsvRecordKind::Assessment: {
        persistence::CourseRepository courses(connection);
        const auto listedCourses = courses.list(100000, 0);
        if (!listedCourses) {
            return listedCourses.error();
        }
        persistence::AssessmentRepository repository(connection);
        for (const auto& course : listedCourses.value().items) {
            const auto listed = repository.listByCourse(course.id);
            if (!listed) {
                return listed.error();
            }
            for (const auto& record : listed.value()) {
                records.push_back({{"courseId", record.courseId},
                                   {"title", record.title},
                                   {"dueAt", record.dueAt ? formatIsoInstant(*record.dueAt) : std::string{}}});
            }
        }
        break;
    }
    case interoperability::CsvRecordKind::CalendarEntry: {
        persistence::CalendarEventRepository repository(connection);
        const auto listed = repository.listInRange(from, to, 100000, 0);
        if (!listed) {
            return listed.error();
        }
        for (const auto& record : listed.value().items) {
            records.push_back({{"title", record.title},
                               {"startsAt", formatIsoInstant(record.startsAt)},
                               {"endsAt", formatIsoInstant(record.endsAt)}});
        }
        break;
    }
    case interoperability::CsvRecordKind::Resource: {
        persistence::ResourceRepository repository(connection);
        const auto listed = repository.list();
        if (!listed) {
            return listed.error();
        }
        for (const auto& record : listed.value()) {
            records.push_back({{"name", record.name}});
        }
        break;
    }
    case interoperability::CsvRecordKind::HistoricalSession: {
        persistence::ActualSessionRepository repository(connection);
        const auto listed = repository.listInRange(from, to);
        if (!listed) {
            return listed.error();
        }
        for (const auto& record : listed.value()) {
            records.push_back(
                {{"responsibilityId", record.responsibilityId}, {"startedAt", formatIsoInstant(record.startedAt)}});
        }
        break;
    }
    }
    return records;
}

} // namespace

int runImportCsv(const std::vector<std::string>& args)
{
    std::vector<std::string> rest = args;
    const bool json = takeJsonFlag(rest);

    std::vector<interoperability::CsvFieldMapping> mappings;
    std::vector<std::string> positional;
    bool dryRun = false;
    bool keepDuplicates = false;
    for (std::size_t i = 0; i < rest.size(); ++i) {
        if (rest[i] == "--dry-run") {
            dryRun = true;
        } else if (rest[i] == "--map" && i + 1 < rest.size()) {
            const std::string spec = rest[++i];
            const std::size_t equals = spec.find('=');
            if (equals == std::string::npos) {
                return usageError("--map expects <column>=<field>");
            }
            mappings.push_back({spec.substr(equals + 1), -1, spec.substr(0, equals)});
        } else if (rest[i] == "--duplicates" && i + 1 < rest.size()) {
            const std::string policy = rest[++i];
            if (policy == "keep") {
                keepDuplicates = true;
            } else if (policy != "skip") {
                return usageError("unsupported duplicate policy '" + policy + "' (use skip or keep)");
            }
        } else {
            positional.push_back(rest[i]);
        }
    }
    if (positional.size() != 3) {
        return usageError("import-csv expects <kind> <csv-file> <database>");
    }
    const auto kind = parseRecordKind(positional[0]);
    if (!kind) {
        return usageError("unknown record kind '" + positional[0] + "'");
    }
    const auto text = readTextFile(positional[1]);
    if (!text) {
        return reportError(text.error());
    }
    const auto table = interoperability::parseCsv(text.value());
    if (!table) {
        return reportError(table.error());
    }

    interoperability::CsvRecordImportOptions options;
    options.kind = *kind;
    options.mapping = mappings;

    const auto status = persistence::inspectDatabase(positional[2]);
    if (!status) {
        return reportError(status.error());
    }
    if (status.value().kind != persistence::DatabaseKind::CurrentEquilorien) {
        std::cerr << "error: not a current Equilorien database: " << persistence::toString(status.value().kind) << "\n";
        return 1;
    }
    {
        auto readOnly = persistence::Connection::open(positional[2], persistence::OpenMode::ReadOnly);
        if (!readOnly) {
            return reportError(readOnly.error());
        }
        auto existing = existingCsvRecords(readOnly.value(), *kind);
        if (!existing) {
            return reportError(existing.error());
        }
        options.existing = std::move(existing.value());
    }
    const auto preview = interoperability::previewRecords(table.value(), options, table.value().rows.size());
    if (!preview) {
        return reportError(preview.error());
    }
    const auto& value = preview.value();

    if (value.invalidRows > 0) {
        printRowIssues(value);
        std::cerr << "error: " << value.invalidRows << " invalid row(s); nothing was imported\n";
        return 1;
    }
    if (dryRun) {
        if (json) {
            interoperability::JsonValue report = interoperability::JsonValue::object();
            report.set("kind", interoperability::toString(*kind));
            report.set("rows", static_cast<std::int64_t>(value.totalDataRows));
            report.set("duplicates", static_cast<std::int64_t>(value.duplicateRows));
            report.set("dryRun", true);
            printJson(report);
            return 0;
        }
        std::cout << "kind=" << interoperability::toString(*kind) << " rows=" << value.totalDataRows
                  << " duplicates=" << value.duplicateRows << " dry-run=yes\n";
        return 0;
    }

    auto connection = persistence::Connection::open(positional[2], persistence::OpenMode::ReadWrite);
    if (!connection) {
        return reportError(connection.error());
    }
    auto transaction = persistence::Transaction::begin(connection.value());
    if (!transaction) {
        return reportError(transaction.error());
    }

    int imported = 0;
    int skipped = 0;
    for (const auto& row : value.rows) {
        if (row.duplicate && !keepDuplicates) {
            ++skipped;
            continue;
        }
        if (const auto applied = applyCsvRecord(connection.value(), *kind, row.fields); !applied) {
            return reportError(applied.error());
        }
        ++imported;
    }
    if (const auto committed = transaction.value().commit(); !committed) {
        return reportError(committed.error());
    }

    if (json) {
        interoperability::JsonValue report = interoperability::JsonValue::object();
        report.set("kind", interoperability::toString(*kind));
        report.set("rows", static_cast<std::int64_t>(value.totalDataRows));
        report.set("imported", imported);
        report.set("skipped", skipped);
        report.set("duplicates", static_cast<std::int64_t>(value.duplicateRows));
        printJson(report);
        return 0;
    }
    std::cout << "kind=" << interoperability::toString(*kind) << " rows=" << value.totalDataRows
              << " imported=" << imported << " skipped=" << skipped << " duplicates=" << value.duplicateRows << "\n";
    return 0;
}

int runExportCsv(const std::vector<std::string>& args)
{
    std::vector<std::string> rest = args;
    const bool json = takeJsonFlag(rest);
    if (rest.size() != 3) {
        return usageError("export-csv expects <kind> <database> <csv-file>");
    }
    const auto kind = parseRecordKind(rest[0]);
    if (!kind) {
        return usageError("unknown record kind '" + rest[0] + "'");
    }
    const auto status = persistence::inspectDatabase(rest[1]);
    if (!status) {
        return reportError(status.error());
    }
    if (status.value().kind != persistence::DatabaseKind::CurrentEquilorien) {
        std::cerr << "error: not a current Equilorien database: " << persistence::toString(status.value().kind) << "\n";
        return 1;
    }
    auto connection = persistence::Connection::open(rest[1], persistence::OpenMode::ReadOnly);
    if (!connection) {
        return reportError(connection.error());
    }

    std::vector<interoperability::CsvRecordFields> records;
    const core::Instant from(std::chrono::seconds(0));
    const core::Instant to(std::chrono::seconds(7258118400LL));
    switch (*kind) {
    case interoperability::CsvRecordKind::Responsibility: {
        persistence::ResponsibilityRepository repository(connection.value());
        const auto page = repository.list({}, 100000, 0);
        if (!page) {
            return reportError(page.error());
        }
        for (const auto& record : page.value().items) {
            records.push_back({{"id", record.id},
                               {"title", record.title},
                               {"status", record.status},
                               {"deadline", record.deadline ? formatIsoInstant(*record.deadline) : std::string{}},
                               {"description", record.description},
                               {"notes", record.notes}});
        }
        break;
    }
    case interoperability::CsvRecordKind::Participant: {
        persistence::ParticipantRepository repository(connection.value());
        const auto listed = repository.list();
        if (!listed) {
            return reportError(listed.error());
        }
        for (const auto& record : listed.value()) {
            records.push_back(
                {{"id", record.id}, {"name", record.name}, {"email", record.email}, {"timeZone", record.timeZone}});
        }
        break;
    }
    case interoperability::CsvRecordKind::Availability: {
        persistence::ParticipantAvailabilityRepository repository(connection.value());
        const auto listed = repository.listOverlapping(from, to);
        if (!listed) {
            return reportError(listed.error());
        }
        for (const auto& record : listed.value()) {
            records.push_back({{"id", record.id},
                               {"participantId", record.participantId},
                               {"startsAt", formatIsoInstant(record.startsAt)},
                               {"endsAt", formatIsoInstant(record.endsAt)},
                               {"status", record.status},
                               {"source", record.source},
                               {"privacy", record.privacy}});
        }
        break;
    }
    case interoperability::CsvRecordKind::GradeRecord: {
        persistence::GradeRecordRepository repository(connection.value());
        const auto listed = repository.listAll();
        if (!listed) {
            return reportError(listed.error());
        }
        for (const auto& record : listed.value()) {
            records.push_back({{"id", record.id},
                               {"courseId", record.courseId},
                               {"assessmentId", record.assessmentId.value_or("")},
                               {"pointsEarned", std::to_string(record.pointsEarned)},
                               {"pointsPossible", std::to_string(record.pointsPossible)},
                               {"percentage", record.percentage ? std::to_string(*record.percentage) : std::string{}},
                               {"letterGrade", record.letterGrade},
                               {"recordedAt", formatIsoInstant(record.recordedAt)},
                               {"exempt", record.exempt ? "true" : "false"},
                               {"extraCredit", record.extraCredit ? "true" : "false"}});
        }
        break;
    }
    case interoperability::CsvRecordKind::Assessment: {
        persistence::CourseRepository courses(connection.value());
        const auto listedCourses = courses.list(100000, 0);
        if (!listedCourses) {
            return reportError(listedCourses.error());
        }
        persistence::AssessmentRepository repository(connection.value());
        for (const auto& course : listedCourses.value().items) {
            const auto listed = repository.listByCourse(course.id);
            if (!listed) {
                return reportError(listed.error());
            }
            for (const auto& record : listed.value()) {
                records.push_back(
                    {{"id", record.id},
                     {"courseId", record.courseId},
                     {"title", record.title},
                     {"kind", record.kind},
                     {"classification", record.classification},
                     {"category", record.category},
                     {"dueAt", record.dueAt ? formatIsoInstant(*record.dueAt) : std::string{}},
                     {"maxPoints", record.maxPoints ? std::to_string(*record.maxPoints) : std::string{}},
                     {"weight", std::to_string(record.weight)},
                     {"preparedness", record.preparedness ? std::to_string(*record.preparedness) : std::string{}},
                     {"expectedPercentage",
                      record.expectedPercentage ? std::to_string(*record.expectedPercentage) : std::string{}},
                     {"targetPercentage",
                      record.targetPercentage ? std::to_string(*record.targetPercentage) : std::string{}},
                     {"ceilingPercentage",
                      record.ceilingPercentage ? std::to_string(*record.ceilingPercentage) : std::string{}},
                     {"preparationMinutes", std::to_string(record.preparationMinutes)},
                     {"extraCredit", record.extraCredit ? "true" : "false"},
                     {"recordedScore", record.recordedScore ? std::to_string(*record.recordedScore) : std::string{}}});
            }
        }
        break;
    }
    case interoperability::CsvRecordKind::CalendarEntry: {
        persistence::CalendarEventRepository repository(connection.value());
        const auto listed = repository.listInRange(from, to, 100000, 0);
        if (!listed) {
            return reportError(listed.error());
        }
        for (const auto& record : listed.value().items) {
            records.push_back({{"id", record.id},
                               {"calendarId", record.calendarId},
                               {"title", record.title},
                               {"startsAt", formatIsoInstant(record.startsAt)},
                               {"endsAt", formatIsoInstant(record.endsAt)},
                               {"allDay", record.allDay ? "true" : "false"},
                               {"location", record.location},
                               {"status", record.status}});
        }
        break;
    }
    case interoperability::CsvRecordKind::Resource: {
        persistence::ResourceRepository repository(connection.value());
        const auto listed = repository.list();
        if (!listed) {
            return reportError(listed.error());
        }
        for (const auto& record : listed.value()) {
            records.push_back({{"id", record.id},
                               {"name", record.name},
                               {"capacity", std::to_string(record.capacity)},
                               {"location", record.location},
                               {"features", record.features},
                               {"setupMinutes", std::to_string(record.setupMinutes)}});
        }
        break;
    }
    case interoperability::CsvRecordKind::HistoricalSession: {
        persistence::ActualSessionRepository repository(connection.value());
        const auto listed = repository.listInRange(from, to);
        if (!listed) {
            return reportError(listed.error());
        }
        for (const auto& record : listed.value()) {
            records.push_back({{"id", record.id},
                               {"responsibilityId", record.responsibilityId},
                               {"startedAt", formatIsoInstant(record.startedAt)},
                               {"endedAt", record.endedAt ? formatIsoInstant(*record.endedAt) : std::string{}},
                               {"minutes", std::to_string(record.minutes)},
                               {"progressFraction", std::to_string(record.progressFraction)},
                               {"outcome", record.outcome}});
        }
        break;
    }
    }

    const std::string output = interoperability::exportRecords(*kind, records);
    std::ofstream file(rest[2], std::ios::binary);
    if (!file) {
        return reportError(core::makeError(core::ErrorCode::Io, "cannot open output file", rest[2]));
    }
    file << output;
    if (!file) {
        return reportError(core::makeError(core::ErrorCode::Io, "write failed", rest[2]));
    }
    if (json) {
        interoperability::JsonValue report = interoperability::JsonValue::object();
        report.set("kind", interoperability::toString(*kind));
        report.set("records", static_cast<std::int64_t>(records.size()));
        report.set("path", rest[2]);
        printJson(report);
        return 0;
    }
    std::cout << "kind=" << interoperability::toString(*kind) << " records=" << records.size() << " path=" << rest[2]
              << "\n";
    return 0;
}

namespace {

enum class DocumentKind {
    Workspace,
    Availability,
    Scenario,
    Profile,
    Plan
};

std::optional<DocumentKind> parseDocumentKind(const std::string& name)
{
    if (name == "workspace") {
        return DocumentKind::Workspace;
    }
    if (name == "availability") {
        return DocumentKind::Availability;
    }
    if (name == "scenario") {
        return DocumentKind::Scenario;
    }
    if (name == "profile") {
        return DocumentKind::Profile;
    }
    if (name == "plan") {
        return DocumentKind::Plan;
    }
    return std::nullopt;
}

const char* documentKindName(DocumentKind kind)
{
    switch (kind) {
    case DocumentKind::Workspace: return "workspace";
    case DocumentKind::Availability: return "availability";
    case DocumentKind::Scenario: return "scenario";
    case DocumentKind::Profile: return "profile";
    case DocumentKind::Plan: return "plan";
    }
    return "unknown";
}

// Validates a raw document against its versioned schema and returns the
// canonical current-version form. Unsupported schema versions and format
// mismatches are rejected here, never silently upgraded.
core::Result<interoperability::JsonValue> canonicalize(DocumentKind kind, const interoperability::JsonValue& value)
{
    switch (kind) {
    case DocumentKind::Workspace: {
        const auto document = interoperability::WorkspaceDocument::fromJson(value);
        return document ? document.value().toJson() : core::Result<interoperability::JsonValue>(document.error());
    }
    case DocumentKind::Availability: {
        const auto document = interoperability::AvailabilityDocument::fromJson(value);
        return document ? document.value().toJson() : core::Result<interoperability::JsonValue>(document.error());
    }
    case DocumentKind::Scenario: {
        const auto document = interoperability::ScenarioDocument::fromJson(value);
        return document ? document.value().toJson() : core::Result<interoperability::JsonValue>(document.error());
    }
    case DocumentKind::Profile: {
        const auto document = interoperability::ProfileDocument::fromJson(value);
        return document ? document.value().toJson() : core::Result<interoperability::JsonValue>(document.error());
    }
    case DocumentKind::Plan: {
        const auto document = interoperability::PlanDocument::fromJson(value);
        return document ? document.value().toJson() : core::Result<interoperability::JsonValue>(document.error());
    }
    }
    return core::makeError(core::ErrorCode::InvalidArgument, "unknown document kind");
}

using PreferenceWriter = std::function<core::Status(const std::string&, const std::string&)>;

PreferenceWriter preferenceWriter(persistence::PreferenceRepository& repository)
{
    return [&repository](const std::string& key, const std::string& value) -> core::Status {
        persistence::PreferenceRecord record;
        record.key = key;
        record.value = value;
        return repository.upsert(record);
    };
}

core::Status storeDocumentPreferences(const std::string& prefix,
                                      const std::vector<std::pair<std::string, std::string>>& fields,
                                      const PreferenceWriter& write)
{
    for (const auto& field : fields) {
        if (field.second.empty()) {
            continue;
        }
        if (core::Status stored = write(prefix + field.first, field.second); !stored) {
            return stored;
        }
    }
    return core::Status{};
}

core::Status applyDocumentToWorkspace(const std::string& databasePath, const std::string& participantId,
                                      const std::string& recordId, DocumentKind kind,
                                      const interoperability::JsonValue& value)
{
    auto status = persistence::inspectDatabase(databasePath);
    if (!status) {
        return status.error();
    }
    if (status.value().kind != persistence::DatabaseKind::CurrentEquilorien) {
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "not a current Equilorien database: " +
                                   std::string(persistence::toString(status.value().kind)),
                               databasePath);
    }
    auto connection = persistence::Connection::open(databasePath, persistence::OpenMode::ReadWrite);
    if (!connection) {
        return connection.error();
    }
    auto transaction = persistence::Transaction::begin(connection.value());
    if (!transaction) {
        return transaction.error();
    }
    persistence::PreferenceRepository preferences(connection.value());
    const PreferenceWriter write = preferenceWriter(preferences);

    switch (kind) {
    case DocumentKind::Workspace: {
        const auto document = interoperability::WorkspaceDocument::fromJson(value);
        if (!document) {
            return document.error();
        }
        std::string modules;
        for (const std::string& module : document.value().modules) {
            modules += (modules.empty() ? "" : ",") + module;
        }
        if (core::Status stored =
                storeDocumentPreferences("interchange.workspace.",
                                         {{"name", document.value().name},
                                          {"timeZone", document.value().timeZone},
                                          {"units", document.value().units},
                                          {"modules", modules},
                                          {"settings", interoperability::serializeJson(document.value().settings)}},
                                         write);
            !stored) {
            return stored;
        }
        break;
    }
    case DocumentKind::Profile: {
        const auto document = interoperability::ProfileDocument::fromJson(value);
        if (!document) {
            return document.error();
        }
        if (core::Status stored = storeDocumentPreferences(
                "interchange.profile.",
                {{"displayName", document.value().displayName},
                 {"timeZone", document.value().timeZone},
                 {"units", document.value().units},
                 {"preferences", interoperability::serializeJson(document.value().preferences)}},
                write);
            !stored) {
            return stored;
        }
        break;
    }
    case DocumentKind::Availability: {
        const auto document = interoperability::AvailabilityDocument::fromJson(value);
        if (!document) {
            return document.error();
        }
        if (participantId.empty()) {
            return core::makeError(core::ErrorCode::InvalidArgument,
                                   "an availability document cannot be mapped without --participant <id>");
        }
        if (document.value().timeZone != "UTC") {
            return core::makeError(core::ErrorCode::Unsupported,
                                   "time zone '" + document.value().timeZone +
                                       "' cannot be resolved without a time-zone database; only UTC is supported here");
        }
        {
            auto exists =
                connection.value().prepare("SELECT COUNT(*) FROM participants WHERE id = ? AND archived_at IS NULL");
            if (!exists) {
                return exists.error();
            }
            if (core::Status bound = exists.value().bind(1, participantId); !bound) {
                return bound;
            }
            auto row = exists.value().step();
            if (!row) {
                return row.error();
            }
            if (exists.value().columnInt64(0) == 0) {
                return core::makeError(core::ErrorCode::NotFound, "no such participant", participantId);
            }
        }
        const core::FixedOffsetZoneConverter converter;
        persistence::ParticipantAvailabilityRepository repository(connection.value());
        for (const auto& window : document.value().windows) {
            const auto start = converter.toInstant(core::ZonedDateTime{window.date, window.start, "UTC"});
            const auto end = converter.toInstant(core::ZonedDateTime{window.date, window.end, "UTC"});
            if (!start || !end || *end <= *start) {
                return core::makeError(core::ErrorCode::Validation, "availability window on " +
                                                                        window.date.toIsoString() +
                                                                        " has an invalid interval");
            }
            persistence::ParticipantAvailabilityRecord record;
            record.participantId = participantId;
            record.startsAt = *start;
            record.endsAt = *end;
            record.source = "interchange";
            record.recurrenceDescriptor = window.recurrence;
            auto inserted = repository.insert(record);
            if (!inserted) {
                return inserted.error();
            }
        }
        break;
    }
    case DocumentKind::Scenario: {
        const auto document = interoperability::ScenarioDocument::fromJson(value);
        if (!document) {
            return document.error();
        }
        persistence::ScenarioRepository scenarios(connection.value());
        persistence::ScenarioRecord record;
        record.id = recordId;
        record.name = document.value().name;
        record.description = "Imported equilorien-scenario";
        auto inserted = scenarios.insert(record);
        if (!inserted) {
            return inserted.error();
        }
        persistence::ScenarioChangeRepository changes(connection.value());
        for (const auto& field : {std::pair{"assumptions", &document.value().assumptions},
                                  std::pair{"objectives", &document.value().objectives}}) {
            persistence::ScenarioChangeRecord change;
            change.scenarioId = inserted.value().id;
            change.entityKind = "interchange";
            change.entityId = field.first;
            change.changeKind = "set";
            change.payload = interoperability::serializeJson(*field.second);
            auto stored = changes.insert(change);
            if (!stored) {
                return stored.error();
            }
        }
        break;
    }
    case DocumentKind::Plan: {
        const auto document = interoperability::PlanDocument::fromJson(value);
        if (!document) {
            return document.error();
        }
        if (document.value().timeZone != "UTC") {
            return core::makeError(core::ErrorCode::Unsupported,
                                   "time zone '" + document.value().timeZone +
                                       "' cannot be resolved without a time-zone database; only UTC is supported here");
        }
        if (document.value().items.empty()) {
            return core::makeError(core::ErrorCode::Validation, "plan document has no items to map");
        }
        const std::string planId = core::generateUuidV4();
        {
            auto insertPlan = connection.value().prepare(
                "INSERT INTO plans(id, name, status, solver_status) VALUES(?, ?, 'draft', 'feasible_heuristic')");
            if (!insertPlan) {
                return insertPlan.error();
            }
            const std::string name =
                document.value().scenarioId.empty() ? "Imported plan" : "Imported plan " + document.value().scenarioId;
            if (core::Status bound = insertPlan.value().bind(1, planId); !bound) {
                return bound;
            }
            if (core::Status bound = insertPlan.value().bind(2, name); !bound) {
                return bound;
            }
            if (auto row = insertPlan.value().step(); !row) {
                return row.error();
            }
        }
        std::int64_t sequence = 0;
        for (const auto& item : document.value().items) {
            if (!item.startsAt) {
                return core::makeError(core::ErrorCode::Validation,
                                       "plan item '" + item.id +
                                           "' has no scheduled time and cannot be mapped into a plan");
            }
            {
                auto exists = connection.value().prepare(
                    "SELECT COUNT(*) FROM responsibilities WHERE id = ? AND deleted_at IS NULL");
                if (!exists) {
                    return exists.error();
                }
                if (core::Status bound = exists.value().bind(1, item.id); !bound) {
                    return bound;
                }
                if (auto row = exists.value().step(); !row) {
                    return row.error();
                }
                if (exists.value().columnInt64(0) == 0) {
                    return core::makeError(core::ErrorCode::Validation,
                                           "plan item '" + item.id + "' does not reference an existing responsibility");
                }
            }
            auto insertEntry = connection.value().prepare(
                "INSERT INTO plan_entries(id, plan_id, responsibility_id, starts_at, ends_at, "
                "planned_minutes, sequence) VALUES(?, ?, ?, ?, ?, ?, ?)");
            if (!insertEntry) {
                return insertEntry.error();
            }
            const std::int64_t startSeconds = item.startsAt->time_since_epoch().count();
            const std::int64_t endSeconds = startSeconds + item.duration.seconds();
            const std::string entryId = core::generateUuidV4();
            if (core::Status bound = insertEntry.value().bind(1, entryId); !bound) {
                return bound;
            }
            if (core::Status bound = insertEntry.value().bind(2, planId); !bound) {
                return bound;
            }
            if (core::Status bound = insertEntry.value().bind(3, item.id); !bound) {
                return bound;
            }
            if (core::Status bound = insertEntry.value().bind(4, startSeconds); !bound) {
                return bound;
            }
            if (core::Status bound = insertEntry.value().bind(5, endSeconds); !bound) {
                return bound;
            }
            if (core::Status bound = insertEntry.value().bind(6, item.duration.minutes()); !bound) {
                return bound;
            }
            if (core::Status bound = insertEntry.value().bind(7, sequence++); !bound) {
                return bound;
            }
            if (auto row = insertEntry.value().step(); !row) {
                return row.error();
            }
        }
        break;
    }
    }
    return transaction.value().commit();
}

} // namespace

int runExportDocument(const std::vector<std::string>& args)
{
    std::vector<std::string> rest = args;
    const bool json = takeJsonFlag(rest);
    if (rest.size() != 3) {
        return usageError("export-document expects <kind> <input> <output>");
    }
    const auto kind = parseDocumentKind(rest[0]);
    if (!kind) {
        return usageError("unknown document kind '" + rest[0] + "'");
    }
    const auto document = readJsonFile(rest[1]);
    if (!document) {
        return reportError(document.error());
    }
    const auto canonical = canonicalize(*kind, document.value());
    if (!canonical) {
        return reportError(canonical.error());
    }

    std::ofstream output(rest[2], std::ios::binary);
    if (!output) {
        return reportError(core::makeError(core::ErrorCode::Io, "cannot open output file", rest[2]));
    }
    output << interoperability::serializeJson(canonical.value(), true) << "\n";
    if (!output) {
        return reportError(core::makeError(core::ErrorCode::Io, "write failed", rest[2]));
    }

    if (json) {
        interoperability::JsonValue report = interoperability::JsonValue::object();
        report.set("kind", documentKindName(*kind));
        report.set("input", rest[1]);
        report.set("output", rest[2]);
        const interoperability::JsonValue* schemaVersion = canonical.value().find("schemaVersion");
        report.set("schema_version", schemaVersion != nullptr && schemaVersion->asInteger()
                                         ? interoperability::JsonValue(*schemaVersion->asInteger())
                                         : interoperability::JsonValue(nullptr));
        printJson(report);
        return 0;
    }
    std::cout << "exported kind=" << documentKindName(*kind) << " path=" << rest[2] << "\n";
    return 0;
}

int runImportDocument(const std::vector<std::string>& args)
{
    std::vector<std::string> rest = args;
    const bool json = takeJsonFlag(rest);

    std::string databasePath;
    std::string participantId;
    std::string recordId;
    std::vector<std::string> positional;
    for (std::size_t i = 0; i < rest.size(); ++i) {
        if (rest[i] == "--database" && i + 1 < rest.size()) {
            databasePath = rest[++i];
        } else if (rest[i] == "--participant" && i + 1 < rest.size()) {
            participantId = rest[++i];
        } else if (rest[i] == "--id" && i + 1 < rest.size()) {
            recordId = rest[++i];
        } else {
            positional.push_back(rest[i]);
        }
    }
    if (positional.size() != 2) {
        return usageError("import-document expects <kind> <input> [--database <db>] [--participant <id>]");
    }
    const auto kind = parseDocumentKind(positional[0]);
    if (!kind) {
        return usageError("unknown document kind '" + positional[0] + "'");
    }
    const auto document = readJsonFile(positional[1]);
    if (!document) {
        return reportError(document.error());
    }
    const auto canonical = canonicalize(*kind, document.value());
    if (!canonical) {
        return reportError(canonical.error());
    }

    if (!databasePath.empty()) {
        const auto applied = applyDocumentToWorkspace(databasePath, participantId, recordId, *kind, canonical.value());
        if (!applied) {
            return reportError(applied.error());
        }
        if (json) {
            interoperability::JsonValue report = interoperability::JsonValue::object();
            report.set("kind", documentKindName(*kind));
            report.set("input", positional[1]);
            report.set("database", databasePath);
            report.set("applied", true);
            printJson(report);
            return 0;
        }
        std::cout << "kind=" << documentKindName(*kind) << " applied=yes database=" << databasePath << "\n";
        return 0;
    }

    if (json) {
        interoperability::JsonValue report = interoperability::JsonValue::object();
        report.set("kind", documentKindName(*kind));
        report.set("input", positional[1]);
        report.set("valid", true);
        report.set("document", canonical.value());
        printJson(report);
        return 0;
    }

    const interoperability::JsonValue& value = canonical.value();
    const auto schemaVersion = value.find("schemaVersion");
    const auto units = value.find("units");
    std::cout << "kind=" << documentKindName(*kind) << " valid=yes"
              << " schema_version="
              << (schemaVersion && schemaVersion->asInteger() ? std::to_string(*schemaVersion->asInteger()) : "?")
              << " units=" << (units && units->asString() ? *units->asString() : "?") << "\n";
    if (const auto* timeZone = value.find("timeZone"); timeZone != nullptr && timeZone->asString() != nullptr) {
        std::cout << "time_zone=" << *timeZone->asString() << "\n";
    }
    if (const auto* name = value.find("name"); name != nullptr && name->asString() != nullptr) {
        std::cout << "name=" << *name->asString() << "\n";
    }
    if (const auto* displayName = value.find("displayName");
        displayName != nullptr && displayName->asString() != nullptr) {
        std::cout << "display_name=" << *displayName->asString() << "\n";
    }
    if (const auto* items = value.find("items"); items != nullptr && items->asArray() != nullptr) {
        std::cout << "items=" << items->asArray()->size() << "\n";
    }
    if (const auto* windows = value.find("windows"); windows != nullptr && windows->asArray() != nullptr) {
        std::cout << "windows=" << windows->asArray()->size() << "\n";
    }
    return 0;
}

int runExportScenario(const std::vector<std::string>& args)
{
    std::vector<std::string> rest = args;
    const bool json = takeJsonFlag(rest);
    if (rest.size() != 3) {
        return usageError("export-scenario expects <database> <scenario-id> <output-json>");
    }
    const auto status = persistence::inspectDatabase(rest[0]);
    if (!status) {
        return reportError(status.error());
    }
    if (status.value().kind != persistence::DatabaseKind::CurrentEquilorien) {
        std::cerr << "error: not a current Equilorien database: " << persistence::toString(status.value().kind) << "\n";
        return 1;
    }
    auto connection = persistence::Connection::open(rest[0], persistence::OpenMode::ReadOnly);
    if (!connection) {
        return reportError(connection.error());
    }
    persistence::ScenarioRepository scenarios(connection.value());
    const auto scenario = scenarios.get(rest[1]);
    if (!scenario) {
        return reportError(scenario.error());
    }
    if (!scenario.value()) {
        return reportError(core::makeError(core::ErrorCode::NotFound, "no such scenario", rest[1]));
    }

    interoperability::ScenarioDocument document;
    document.name = scenario.value()->name;
    document.timeZone = "UTC";
    persistence::ScenarioChangeRepository changes(connection.value());
    const auto stored = changes.listForScenario(rest[1]);
    if (!stored) {
        return reportError(stored.error());
    }
    for (const auto& change : stored.value()) {
        if (change.entityKind != "interchange") {
            continue;
        }
        const auto parsed = interoperability::parseJson(change.payload);
        if (!parsed) {
            continue; // a malformed payload is not a document field
        }
        if (change.entityId == "assumptions") {
            document.assumptions = parsed.value();
        } else if (change.entityId == "objectives") {
            document.objectives = parsed.value();
        }
    }

    const interoperability::JsonValue value = document.toJson();
    std::ofstream output(rest[2], std::ios::binary);
    if (!output) {
        return reportError(core::makeError(core::ErrorCode::Io, "cannot open output file", rest[2]));
    }
    output << interoperability::serializeJson(value, true) << "\n";
    if (!output) {
        return reportError(core::makeError(core::ErrorCode::Io, "write failed", rest[2]));
    }
    if (json) {
        interoperability::JsonValue report = interoperability::JsonValue::object();
        report.set("scenario", rest[1]);
        report.set("name", document.name);
        report.set("path", rest[2]);
        printJson(report);
        return 0;
    }
    std::cout << "scenario=" << rest[1] << " name=" << document.name << " path=" << rest[2] << "\n";
    return 0;
}

} // namespace equilorien::cli
