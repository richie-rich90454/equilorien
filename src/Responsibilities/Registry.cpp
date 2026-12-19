#include "Responsibilities/Registry.h"

#include <algorithm>
#include <initializer_list>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace equilorien::responsibilities {
namespace {

using core::Duration;

FieldDefinition makeField(std::string id, std::string label, FieldValueType type, std::string section,
                          bool required = false, bool advanced = false,
                          std::vector<std::string> enumerationValues = {})
{
    FieldDefinition field;
    field.id = std::move(id);
    field.label = std::move(label);
    field.valueType = type;
    field.section = std::move(section);
    field.required = required;
    field.advanced = advanced;
    field.enumerationValues = std::move(enumerationValues);
    return field;
}

FieldDefinition text(std::string id, std::string label, std::string section, bool required = false)
{
    return makeField(std::move(id), std::move(label), FieldValueType::Text, std::move(section), required);
}

FieldDefinition longText(std::string id, std::string label, std::string section, bool required = false,
                         bool advanced = false)
{
    return makeField(std::move(id), std::move(label), FieldValueType::LongText, std::move(section), required,
        advanced);
}

FieldDefinition integerField(std::string id, std::string label, std::string section)
{
    return makeField(std::move(id), std::move(label), FieldValueType::Integer, std::move(section));
}

FieldDefinition decimalField(std::string id, std::string label, std::string section)
{
    return makeField(std::move(id), std::move(label), FieldValueType::Decimal, std::move(section));
}

FieldDefinition percentage(std::string id, std::string label, std::string section)
{
    return makeField(std::move(id), std::move(label), FieldValueType::Percentage, std::move(section));
}

FieldDefinition percentagePoints(std::string id, std::string label, std::string section)
{
    return makeField(std::move(id), std::move(label), FieldValueType::PercentagePoints, std::move(section));
}

FieldDefinition booleanField(std::string id, std::string label, std::string section)
{
    return makeField(std::move(id), std::move(label), FieldValueType::Boolean, std::move(section));
}

FieldDefinition durationField(std::string id, std::string label, std::string section)
{
    return makeField(std::move(id), std::move(label), FieldValueType::Duration, std::move(section));
}

FieldDefinition dateField(std::string id, std::string label, std::string section)
{
    return makeField(std::move(id), std::move(label), FieldValueType::Date, std::move(section));
}

FieldDefinition dateTimeField(std::string id, std::string label, std::string section)
{
    return makeField(std::move(id), std::move(label), FieldValueType::DateTime, std::move(section));
}

FieldDefinition listField(std::string id, std::string label, std::string section)
{
    return makeField(std::move(id), std::move(label), FieldValueType::List, std::move(section));
}

FieldDefinition referenceField(std::string id, std::string label, std::string section, bool required = false)
{
    return makeField(std::move(id), std::move(label), FieldValueType::Reference, std::move(section), required);
}

FieldDefinition enumField(std::string id, std::string label, std::string section,
                          std::vector<std::string> values, bool required = false)
{
    return makeField(std::move(id), std::move(label), FieldValueType::Enumeration, std::move(section), required,
        false, std::move(values));
}

FieldDefinition ordinalField(std::string id, std::string label, std::string section,
                             std::vector<std::string> values)
{
    return makeField(std::move(id), std::move(label), FieldValueType::Ordinal, std::move(section), false, false,
        std::move(values));
}

Duration minutes(double value) { return Duration::fromMinutes(value); }
Duration hours(double value) { return Duration::fromMinutes(value * 60.0); }
Duration days(double value) { return Duration::fromMinutes(value * 24.0 * 60.0); }

ReminderRules remind(std::initializer_list<Duration> leadTimes, bool repeat = true)
{
    return ReminderRules{std::vector<Duration>(leadTimes), repeat};
}

ReminderRules academicReminders()
{
    return remind({days(7), days(2), days(1)});
}
ReminderRules developmentReminders()
{
    return remind({days(2), hours(4)});
}
ReminderRules organizationalReminders()
{
    return remind({days(1), hours(1)});
}
ReminderRules personalReminders()
{
    return remind({days(1), hours(1)});
}

std::string categoryOf(const std::string& id)
{
    const std::size_t dot = id.find('.');
    return dot == std::string::npos ? id : id.substr(0, dot);
}

void appendUnique(std::vector<std::string>& target, const std::vector<std::string>& source)
{
    for (const std::string& item : source) {
        if (std::find(target.begin(), target.end(), item) == target.end()) {
            target.push_back(item);
        }
    }
}

std::vector<FieldDefinition> baseFields(const std::string& category)
{
    if (category == "academic") {
        return {text("course", "Course", "Context", true),
            enumField("assessment-format", "Assessment format", "Context",
                {"written", "oral", "practical", "take-home", "online"}),
            percentage("grade-weight", "Grade weight", "Evaluation"),
            text("submission-channel", "Submission channel", "Logistics")};
    }
    if (category == "development") {
        return {text("repository", "Repository", "Context"), text("component", "Component", "Context"),
            enumField("priority", "Priority", "Planning", {"low", "medium", "high", "critical"}),
            longText("acceptance-criteria", "Acceptance criteria", "Evaluation")};
    }
    if (category == "organizational") {
        return {text("location", "Location", "Context"), listField("participants", "Participants", "People"),
            text("organizer", "Organizer", "People")};
    }
    return {text("location", "Location", "Context"),
        enumField("context", "Context", "Context", {"home", "away", "online", "phone"})};
}

std::map<std::string, FieldValue> baseDefaults(const std::string& category)
{
    if (category == "academic") {
        return {{"assessment-format", std::string("written")}, {"grade-weight", 0.0},
            {"submission-channel", std::string()}};
    }
    if (category == "development") {
        return {{"repository", std::string()}, {"component", std::string()},
            {"priority", std::string("medium")}};
    }
    if (category == "organizational") {
        return {{"location", std::string()}, {"participants", std::vector<std::string>{}},
            {"organizer", std::string()}};
    }
    return {{"location", std::string()}, {"context", std::string("home")}};
}

std::vector<std::string> baseBindings(const std::string& category)
{
    if (category == "academic") {
        return {"benefit.grade-impact", "duration.three-point", "scheduling.deadline-pressure",
            "dependency.submission-gate"};
    }
    if (category == "development") {
        return {"benefit.delivery-impact", "duration.three-point", "scheduling.focus-block",
            "dependency.review-gate"};
    }
    if (category == "organizational") {
        return {"benefit.commitment-impact", "duration.fixed-event", "scheduling.calendar",
            "dependency.participant"};
    }
    return {"benefit.wellbeing-impact", "duration.three-point", "scheduling.energy-window",
        "dependency.personal-resource"};
}

std::vector<std::string> baseMetrics(const std::string& category)
{
    if (category == "academic") {
        return {"expected-benefit", "urgency", "deadline-flexibility", "recoverability",
            "dependency-impact", "completion-threshold"};
    }
    if (category == "development") {
        return {"expected-benefit", "urgency", "dependency-impact", "opportunity-cost",
            "cognitive-demand", "uncertainty"};
    }
    if (category == "organizational") {
        return {"importance", "urgency", "dependency-impact", "participant-inconvenience",
            "fairness-history"};
    }
    return {"importance", "urgency", "neglect-cost", "recoverability", "personal-preference",
        "fatigue"};
}

std::vector<ResponsibilityProfile> makePresets()
{
    std::vector<ResponsibilityProfile> presets;
    presets.reserve(50);

    auto add = [&presets](std::string id, std::string name, SchedulingBehavior scheduling,
                          ProgressBehavior progress, ReminderRules reminders,
                          std::vector<FieldDefinition> fields,
                          std::map<std::string, FieldValue> defaults = {},
                          std::vector<std::string> bindings = {},
                          std::vector<std::string> metrics = {}) {
        ResponsibilityProfile profile;
        profile.id = id;
        profile.displayName = name;
        profile.category = categoryOf(id);
        profile.scheduling.defaultBehavior = scheduling;
        profile.progress = progress;
        profile.reminders = std::move(reminders);
        for (FieldDefinition& field : baseFields(profile.category)) {
            profile.fields.push_back(std::move(field));
        }
        for (FieldDefinition& field : fields) {
            profile.fields.push_back(std::move(field));
        }
        profile.defaults = baseDefaults(profile.category);
        for (auto& [key, value] : defaults) {
            profile.defaults[key] = std::move(value);
        }
        profile.modelBindings = baseBindings(profile.category);
        appendUnique(profile.modelBindings, bindings);
        profile.decisionMetrics = baseMetrics(profile.category);
        appendUnique(profile.decisionMetrics, metrics);
        presets.push_back(std::move(profile));
    };

    // -----------------------------------------------------------------------
    // Academic (15)
    // -----------------------------------------------------------------------
    add("academic.major-assessment", "Major assessment", SchedulingBehavior::Divisible,
        {0.90, 0.25}, academicReminders(),
        {durationField("prep-hours", "Preparation hours", "Work"),
            listField("sections", "Sections", "Structure"),
            longText("rubric", "Rubric", "Evaluation", false, true)},
        {{"grade-weight", 40.0}, {"prep-hours", minutes(180)}},
        {"scheduling.fixed-deadline"}, {"deadline-flexibility"});

    add("academic.minor-assessment", "Minor assessment", SchedulingBehavior::Divisible,
        {0.90, 0.20}, academicReminders(),
        {listField("sections", "Sections", "Structure"),
            longText("rubric", "Rubric", "Evaluation", false, true)},
        {{"grade-weight", 15.0}});

    add("academic.examination", "Examination", SchedulingBehavior::Fixed,
        {1.00, 0.00}, academicReminders(),
        {durationField("exam-duration", "Exam duration", "Logistics"),
            booleanField("open-book", "Open book", "Logistics"),
            listField("permitted-materials", "Permitted materials", "Logistics")},
        {{"open-book", false}, {"permitted-materials", std::vector<std::string>{}}},
        {"scheduling.fixed-time"}, {"preparedness"});

    add("academic.quiz", "Quiz", SchedulingBehavior::Fixed,
        {1.00, 0.00}, academicReminders(),
        {listField("topics", "Topics", "Content"),
            durationField("time-limit", "Time limit", "Logistics")},
        {{"grade-weight", 5.0}}, {"scheduling.fixed-time"});

    add("academic.essay", "Essay", SchedulingBehavior::Divisible,
        {0.85, 0.20}, academicReminders(),
        {integerField("word-count", "Word count", "Content"),
            enumField("citation-style", "Citation style", "Content",
                {"apa", "mla", "chicago", "ieee", "other"}),
            dateField("draft-due", "Draft due", "Logistics")},
        {{"word-count", std::int64_t{2000}}, {"citation-style", std::string("apa")}},
        {"duration.writing-curve"});

    add("academic.homework", "Homework", SchedulingBehavior::Divisible,
        {1.00, 0.00}, academicReminders(),
        {listField("problems", "Problems", "Content"),
            booleanField("collaboration-allowed", "Collaboration allowed", "Policy")},
        {{"grade-weight", 5.0}, {"collaboration-allowed", false}});

    add("academic.problem-set", "Problem set", SchedulingBehavior::Divisible,
        {0.90, 0.15}, academicReminders(),
        {integerField("problem-count", "Problem count", "Content"),
            booleanField("proof-based", "Proof based", "Content")},
        {{"proof-based", false}});

    add("academic.laboratory-report", "Laboratory report", SchedulingBehavior::Divisible,
        {0.90, 0.20}, academicReminders(),
        {dateTimeField("lab-session", "Lab session", "Logistics"),
            booleanField("data-attached", "Data attached", "Deliverable"),
            longText("hazards", "Hazards", "Safety", false, true)},
        {{"data-attached", false}}, {"dependency.lab-session"});

    add("academic.project-assignment", "Project assignment", SchedulingBehavior::Divisible,
        {0.90, 0.25}, academicReminders(),
        {integerField("team-size", "Team size", "People"),
            listField("deliverables", "Deliverables", "Structure"),
            booleanField("presentation-required", "Presentation required", "Evaluation")},
        {{"team-size", std::int64_t{1}}, {"presentation-required", false}},
        {"dependency.team-gate"});

    add("academic.presentation", "Presentation", SchedulingBehavior::Fixed,
        {0.95, 0.30}, academicReminders(),
        {durationField("duration-minutes", "Duration", "Logistics"),
            text("audience", "Audience", "Context"),
            booleanField("slides-required", "Slides required", "Deliverable")},
        {{"slides-required", true}}, {"scheduling.fixed-time"}, {"preparedness"});

    add("academic.reading-assignment", "Reading assignment", SchedulingBehavior::Divisible,
        {1.00, 0.00}, academicReminders(),
        {integerField("pages", "Pages", "Content"), text("source", "Source", "Content"),
            booleanField("notes-required", "Notes required", "Deliverable")},
        {{"pages", std::int64_t{0}}, {"notes-required", false}});

    add("academic.memorization", "Memorization", SchedulingBehavior::Recurring,
        {1.00, 0.10}, remind({days(1)}),
        {integerField("items", "Items", "Content"),
            integerField("review-interval-days", "Review interval (days)", "Scheduling"),
            booleanField("recall-test", "Recall test", "Evaluation")},
        {{"items", std::int64_t{0}}, {"review-interval-days", std::int64_t{1}},
            {"recall-test", false}},
        {"scheduling.spaced-repetition"});

    add("academic.practical-assessment", "Practical assessment", SchedulingBehavior::Fixed,
        {1.00, 0.00}, academicReminders(),
        {text("station", "Station", "Context", true), listField("equipment", "Equipment", "Logistics"),
            text("supervisor", "Supervisor", "People")},
        {}, {"scheduling.fixed-time"});

    add("academic.retake-correction", "Retake / correction", SchedulingBehavior::Flexible,
        {0.95, 0.20}, academicReminders(),
        {referenceField("original-assessment", "Original assessment", "Recovery"),
            integerField("attempt-number", "Attempt number", "Recovery"),
            percentagePoints("score-cap", "Score cap", "Evaluation")},
        {{"attempt-number", std::int64_t{2}}}, {"recovery.retake"});

    add("academic.academic-application", "Academic application", SchedulingBehavior::ContiguousOnly,
        {1.00, 0.00}, remind({days(14), days(3), days(1)}),
        {text("institution", "Institution", "Context", true), text("program", "Program", "Context"),
            listField("documents", "Documents", "Deliverable"),
            dateField("decision-date", "Decision date", "Logistics")});

    // -----------------------------------------------------------------------
    // Development / project (10)
    // -----------------------------------------------------------------------
    add("development.software-task", "Software task", SchedulingBehavior::Divisible,
        {0.90, 0.15}, developmentReminders(),
        {text("issue-reference", "Issue reference", "Context"), text("branch", "Branch", "Context"),
            longText("test-plan", "Test plan", "Verification")},
        {}, {"verification.test-gate"});

    add("development.bug-fix", "Bug fix", SchedulingBehavior::Divisible,
        {1.00, 0.10}, developmentReminders(),
        {enumField("severity", "Severity", "Context", {"minor", "major", "critical"}),
            longText("reproduction-steps", "Reproduction steps", "Context", true),
            booleanField("regression-test", "Regression test", "Verification")},
        {{"severity", std::string("major")}, {"regression-test", true}},
        {"recovery.regression"});

    add("development.code-review", "Code review", SchedulingBehavior::ContiguousOnly,
        {1.00, 0.00}, developmentReminders(),
        {referenceField("pull-request", "Pull request", "Context", true),
            listField("reviewers", "Reviewers", "People"),
            enumField("review-depth", "Review depth", "Verification",
                {"quick", "normal", "thorough"})},
        {{"review-depth", std::string("normal")}});

    add("development.feature-development", "Feature development", SchedulingBehavior::Divisible,
        {0.90, 0.20}, developmentReminders(),
        {text("user-story", "User story", "Context", true),
            referenceField("design-doc", "Design document", "Context"),
            booleanField("feature-flag", "Feature flag", "Delivery")},
        {{"feature-flag", false}}, {"dependency.design-gate"});

    add("development.technical-research", "Technical research", SchedulingBehavior::Divisible,
        {0.80, 0.10}, developmentReminders(),
        {longText("question", "Question", "Context", true), listField("sources", "Sources", "Work"),
            durationField("timebox", "Timebox", "Planning")},
        {{"timebox", hours(2)}}, {"scheduling.timebox"});

    add("development.experiment", "Experiment", SchedulingBehavior::ContiguousOnly,
        {0.90, 0.20}, developmentReminders(),
        {longText("hypothesis", "Hypothesis", "Context", true), listField("metrics", "Metrics", "Evaluation"),
            longText("abort-criteria", "Abort criteria", "Planning")});

    add("development.documentation", "Documentation", SchedulingBehavior::Divisible,
        {1.00, 0.00}, developmentReminders(),
        {enumField("doc-type", "Document type", "Context", {"readme", "api", "guide", "adr"}),
            text("target-audience", "Target audience", "Context"),
            booleanField("review-required", "Review required", "Verification")},
        {{"doc-type", std::string("guide")}, {"review-required", false}});

    add("development.project-milestone", "Project milestone", SchedulingBehavior::ContiguousOnly,
        {1.00, 0.40}, developmentReminders(),
        {text("milestone", "Milestone", "Context", true),
            longText("exit-criteria", "Exit criteria", "Evaluation"),
            listField("stakeholders", "Stakeholders", "People")},
        {}, {"dependency.milestone-gate"}, {"completion-threshold"});

    add("development.deployment", "Deployment", SchedulingBehavior::Fixed,
        {1.00, 0.50}, developmentReminders(),
        {enumField("environment", "Environment", "Context", {"dev", "staging", "production"}),
            longText("rollback-plan", "Rollback plan", "Safety", true),
            dateTimeField("maintenance-window", "Maintenance window", "Scheduling")},
        {{"environment", std::string("staging")}}, {"scheduling.fixed-window"},
        {"irreversibility"});

    add("development.maintenance", "Maintenance", SchedulingBehavior::Recurring,
        {1.00, 0.10}, remind({days(3)}),
        {text("system", "System", "Context"),
            enumField("recurrence", "Recurrence", "Scheduling", {"daily", "weekly", "monthly", "quarterly"}),
            dateField("last-performed", "Last performed", "History")},
        {{"recurrence", std::string("monthly")}});

    // -----------------------------------------------------------------------
    // Organizational (10)
    // -----------------------------------------------------------------------
    add("organizational.club-meeting", "Club meeting", SchedulingBehavior::Fixed,
        {1.00, 0.00}, organizationalReminders(),
        {longText("agenda", "Agenda", "Content"), booleanField("quorum-required", "Quorum required", "Policy"),
            booleanField("minutes-required", "Minutes required", "Deliverable")},
        {{"quorum-required", false}, {"minutes-required", true}}, {"scheduling.fixed-time"});

    add("organizational.club-administration", "Club administration", SchedulingBehavior::Flexible,
        {1.00, 0.00}, organizationalReminders(),
        {referenceField("document", "Document", "Context"), dateField("submission-deadline", "Submission deadline", "Logistics"),
            text("approver", "Approver", "People")});

    add("organizational.tutoring-session", "Tutoring session", SchedulingBehavior::Fixed,
        {1.00, 0.00}, organizationalReminders(),
        {text("tutee", "Tutee", "People", true), text("topic", "Topic", "Content"),
            durationField("session-duration", "Session duration", "Logistics")},
        {{"session-duration", minutes(60)}}, {"scheduling.fixed-time"});

    add("organizational.tutee-preparation", "Tutee preparation", SchedulingBehavior::Divisible,
        {0.90, 0.10}, organizationalReminders(),
        {text("tutee", "Tutee", "People", true), listField("material", "Material", "Work"),
            text("exercise-set", "Exercise set", "Work")});

    add("organizational.team-coordination", "Team coordination", SchedulingBehavior::Flexible,
        {0.80, 0.10}, organizationalReminders(),
        {text("team", "Team", "People"), text("channel", "Channel", "Logistics"),
            booleanField("blocking-for-others", "Blocking for others", "Impact")},
        {{"blocking-for-others", false}}, {"dependency.participant"});

    add("organizational.group-assignment", "Group assignment", SchedulingBehavior::Divisible,
        {0.90, 0.20}, organizationalReminders(),
        {text("group", "Group", "People"), percentage("contribution-share", "Contribution share", "Evaluation"),
            enumField("meeting-cadence", "Meeting cadence", "Scheduling", {"ad-hoc", "weekly", "biweekly"})},
        {{"meeting-cadence", std::string("weekly")}});

    add("organizational.event-organization", "Event organization", SchedulingBehavior::Divisible,
        {0.90, 0.30}, remind({days(14), days(3), days(1)}),
        {text("venue", "Venue", "Context", true), decimalField("budget", "Budget", "Planning"),
            integerField("attendees", "Attendees", "Planning"),
            booleanField("permit-required", "Permit required", "Policy")},
        {{"attendees", std::int64_t{10}}, {"permit-required", false}});

    add("organizational.communication", "Communication", SchedulingBehavior::Flexible,
        {1.00, 0.00}, organizationalReminders(),
        {text("recipient", "Recipient", "People", true),
            enumField("channel", "Channel", "Logistics", {"email", "chat", "phone", "in-person"}),
            booleanField("response-needed", "Response needed", "Impact")},
        {{"channel", std::string("email")}, {"response-needed", false}});

    add("organizational.application-registration", "Application / registration",
        SchedulingBehavior::ContiguousOnly, {1.00, 0.00}, organizationalReminders(),
        {text("portal", "Portal", "Context", true), text("confirmation-number", "Confirmation number", "Deliverable"),
            decimalField("fee", "Fee", "Planning")});

    add("organizational.administrative-obligation", "Administrative obligation",
        SchedulingBehavior::Flexible, {1.00, 0.00}, organizationalReminders(),
        {text("authority", "Authority", "Context"), text("reference", "Reference", "Context"),
            booleanField("fine-risk", "Fine risk", "Impact")},
        {{"fine-risk", false}});

    // -----------------------------------------------------------------------
    // Personal (15)
    // -----------------------------------------------------------------------
    add("personal.appointment", "Appointment", SchedulingBehavior::Fixed,
        {1.00, 0.00}, remind({days(1), hours(1)}),
        {text("provider", "Provider", "Context"), booleanField("attendance-required", "Attendance required", "Policy")},
        {{"attendance-required", true}}, {"scheduling.fixed-time"});

    add("personal.personal-commitment", "Personal commitment", SchedulingBehavior::Fixed,
        {1.00, 0.00}, personalReminders(),
        {text("person", "Person", "People", true), longText("promise-detail", "Promise detail", "Content")});

    add("personal.exercise", "Exercise", SchedulingBehavior::Flexible,
        {0.80, 0.10}, remind({hours(2)}),
        {enumField("activity", "Activity", "Content", {"cardio", "strength", "mobility", "sport"}),
            durationField("target-duration", "Target duration", "Planning"),
            ordinalField("intensity", "Intensity", "Planning", {"low", "medium", "high"})},
        {{"target-duration", minutes(45)}, {"intensity", std::string("medium")}},
        {"scheduling.energy-window"});

    add("personal.recreation", "Recreation", SchedulingBehavior::Flexible,
        {0.80, 0.00}, ReminderRules{},
        {text("activity", "Activity", "Content"), booleanField("social", "Social", "Context")},
        {{"social", false}});

    add("personal.rest", "Rest", SchedulingBehavior::Flexible,
        {0.80, 0.00}, ReminderRules{},
        {enumField("recovery-target", "Recovery target", "Content", {"mental", "physical", "sleep-debt"}),
            booleanField("quiet-environment", "Quiet environment", "Context")},
        {{"quiet-environment", true}}, {"scheduling.energy-window"});

    add("personal.travel", "Travel", SchedulingBehavior::Fixed,
        {1.00, 0.00}, remind({days(1), hours(2)}),
        {text("destination", "Destination", "Context", true),
            enumField("transport", "Transport", "Logistics", {"car", "train", "flight", "walk", "public"}),
            text("booking-reference", "Booking reference", "Logistics")},
        {}, {"scheduling.fixed-time"});

    add("personal.errand", "Errand", SchedulingBehavior::ContiguousOnly,
        {1.00, 0.00}, personalReminders(),
        {listField("places", "Places", "Logistics"), listField("items", "Items", "Content"),
            booleanField("weather-dependent", "Weather dependent", "Context")},
        {{"weather-dependent", false}});

    add("personal.household-maintenance", "Household maintenance", SchedulingBehavior::Divisible,
        {1.00, 0.00}, personalReminders(),
        {enumField("area", "Area", "Context", {"kitchen", "bathroom", "garden", "repair"}),
            listField("tools", "Tools", "Logistics"),
            enumField("recurrence", "Recurrence", "Scheduling", {"once", "daily", "weekly", "monthly"})},
        {{"recurrence", std::string("weekly")}});

    add("personal.financial-administration", "Financial administration", SchedulingBehavior::Flexible,
        {1.00, 0.00}, remind({days(7), days(1)}),
        {text("account", "Account", "Context"), decimalField("amount", "Amount", "Planning"),
            dateField("due-date", "Due date", "Logistics")},
        {}, {"scheduling.deadline-pressure"}, {"irreversibility"});

    add("personal.purchase-decision", "Purchase decision", SchedulingBehavior::Divisible,
        {0.90, 0.20}, personalReminders(),
        {listField("candidates", "Candidates", "Options"), decimalField("budget", "Budget", "Planning"),
            longText("decision-criteria", "Decision criteria", "Evaluation")},
        {}, {"benefit.decision-quality"}, {"opportunity-cost"});

    add("personal.reservation", "Reservation", SchedulingBehavior::ContiguousOnly,
        {1.00, 0.00}, remind({days(1), hours(1)}),
        {text("provider", "Provider", "Context", true), integerField("party-size", "Party size", "Planning"),
            text("confirmation", "Confirmation", "Deliverable")},
        {{"party-size", std::int64_t{2}}});

    add("personal.long-term-goal", "Long-term goal", SchedulingBehavior::Divisible,
        {0.80, 0.10}, remind({days(7)}),
        {enumField("horizon", "Horizon", "Planning", {"quarter", "year", "multi-year"}),
            listField("milestones", "Milestones", "Structure"),
            enumField("review-cadence", "Review cadence", "Scheduling", {"weekly", "monthly", "quarterly"})},
        {{"review-cadence", std::string("monthly")}}, {"scheduling.review-cycle"});

    add("personal.habit", "Habit", SchedulingBehavior::Recurring,
        {1.00, 0.05}, ReminderRules{},
        {text("cue", "Cue", "Content"), integerField("streak-target", "Streak target", "Planning"),
            enumField("frequency", "Frequency", "Scheduling", {"daily", "weekly", "custom"})},
        {{"streak-target", std::int64_t{21}}, {"frequency", std::string("daily")}},
        {"scheduling.habit-loop"});

    add("personal.sleep", "Sleep", SchedulingBehavior::Recurring,
        {1.00, 0.00}, ReminderRules{},
        {durationField("target-hours", "Target hours", "Planning"),
            durationField("wind-down", "Wind-down", "Planning")},
        {{"target-hours", hours(8)}, {"wind-down", minutes(30)}}, {"scheduling.circadian"});

    add("personal.unstructured-free-time", "Unstructured free time", SchedulingBehavior::Flexible,
        {0.50, 0.00}, ReminderRules{},
        {text("intention", "Intention", "Content"), durationField("duration-cap", "Duration cap", "Planning")},
        {}, {}, {});

    return presets;
}

std::vector<std::string> collectIds(const std::vector<ResponsibilityProfile>& profiles,
                                    const std::string& category)
{
    std::vector<std::string> ids;
    for (const ResponsibilityProfile& profile : profiles) {
        if (profile.category == category) {
            ids.push_back(profile.id);
        }
    }
    return ids;
}

} // namespace

TypeRegistry::TypeRegistry()
    : profiles_(makePresets())
{
    for (std::size_t i = 0; i < profiles_.size(); ++i) {
        index_[profiles_[i].id] = i;
    }
    groups_ = {
        {PresetCategory::Academic, "academic", "Academic", collectIds(profiles_, "academic")},
        {PresetCategory::Development, "development", "Development and project",
            collectIds(profiles_, "development")},
        {PresetCategory::Organizational, "organizational", "Organizational",
            collectIds(profiles_, "organizational")},
        {PresetCategory::Personal, "personal", "Personal", collectIds(profiles_, "personal")},
    };
}

const TypeRegistry& TypeRegistry::builtIn()
{
    static const TypeRegistry registry;
    return registry;
}

const ResponsibilityProfile* TypeRegistry::find(const std::string& id) const
{
    const auto it = index_.find(id);
    return it == index_.end() ? nullptr : &profiles_[it->second];
}

const std::vector<ResponsibilityProfile>& TypeRegistry::all() const
{
    return profiles_;
}

std::vector<const ResponsibilityProfile*> TypeRegistry::byCategory(PresetCategory category) const
{
    std::vector<const ResponsibilityProfile*> result;
    for (const PresetGroup& group : groups_) {
        if (group.category != category) {
            continue;
        }
        for (const std::string& id : group.presetIds) {
            if (const ResponsibilityProfile* profile = find(id)) {
                result.push_back(profile);
            }
        }
    }
    return result;
}

const std::vector<PresetGroup>& TypeRegistry::groups() const
{
    return groups_;
}

std::size_t TypeRegistry::size() const
{
    return profiles_.size();
}

std::optional<ResponsibilityProfile> TypeRegistry::compose(const std::string& presetId,
                                                           const ProfileOverrides& overrides) const
{
    const ResponsibilityProfile* base = find(presetId);
    if (base == nullptr) {
        return std::nullopt;
    }
    ResponsibilityProfile composed = composeProfile(*base, overrides);
    composed.inheritsFrom = presetId;
    return composed;
}

const char* toString(PresetCategory category)
{
    switch (category) {
    case PresetCategory::Academic: return "academic";
    case PresetCategory::Development: return "development";
    case PresetCategory::Organizational: return "organizational";
    case PresetCategory::Personal: return "personal";
    }
    return "unknown";
}

} // namespace equilorien::responsibilities
