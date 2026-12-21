#include "Persistence/Schema.h"

namespace equilorien::persistence {

const char* schemaV1Sql()
{
    // Conventions
    // - TEXT UUID primary keys; timestamps are INTEGER Unix seconds (UTC).
    // - STRICT tables so a wrong type fails at the boundary instead of being
    //   silently coerced.
    // - Deletion semantics are explicit per table: ON DELETE CASCADE for owned
    //   children, SET NULL for optional references, plus archived_at/deleted_at
    //   columns where history must survive.
    return R"sql(
-- ---------------------------------------------------------------------------
-- Workspace, migration bookkeeping, preferences
-- ---------------------------------------------------------------------------
CREATE TABLE workspace (
    id TEXT PRIMARY KEY,
    name TEXT NOT NULL,
    description TEXT NOT NULL DEFAULT '',
    default_time_zone TEXT NOT NULL DEFAULT 'UTC',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;

CREATE TABLE workspace_metadata (
    key TEXT PRIMARY KEY,
    value TEXT NOT NULL,
    updated_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;

CREATE TABLE schema_migrations (
    version INTEGER PRIMARY KEY,
    description TEXT NOT NULL,
    applied_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;

CREATE TABLE preferences (
    key TEXT PRIMARY KEY,
    value TEXT NOT NULL,
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    revision INTEGER NOT NULL DEFAULT 1
) STRICT;

-- ---------------------------------------------------------------------------
-- Responsibility vocabulary and records
-- ---------------------------------------------------------------------------
CREATE TABLE responsibility_types (
    id TEXT PRIMARY KEY,
    name TEXT NOT NULL UNIQUE,
    description TEXT NOT NULL DEFAULT '',
    default_scheduling_behavior TEXT NOT NULL DEFAULT 'flexible',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    archived_at INTEGER
) STRICT;

CREATE TABLE responsibility_categories (
    id TEXT PRIMARY KEY,
    name TEXT NOT NULL,
    parent_id TEXT REFERENCES responsibility_categories(id) ON DELETE SET NULL,
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    archived_at INTEGER
) STRICT;
CREATE UNIQUE INDEX ux_responsibility_categories_name
    ON responsibility_categories (COALESCE(parent_id, ''), name);

CREATE TABLE responsibility_domains (
    id TEXT PRIMARY KEY,
    name TEXT NOT NULL UNIQUE,
    description TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    archived_at INTEGER
) STRICT;

CREATE TABLE responsibilities (
    id TEXT PRIMARY KEY,
    title TEXT NOT NULL CHECK (length(title) > 0),
    description TEXT NOT NULL DEFAULT '',
    type_id TEXT REFERENCES responsibility_types(id) ON DELETE SET NULL,
    category_id TEXT REFERENCES responsibility_categories(id) ON DELETE SET NULL,
    domain_id TEXT REFERENCES responsibility_domains(id) ON DELETE SET NULL,
    parent_id TEXT REFERENCES responsibilities(id) ON DELETE SET NULL,
    owner_id TEXT NOT NULL DEFAULT '',
    status TEXT NOT NULL DEFAULT 'inbox',
    scheduling_behavior TEXT NOT NULL DEFAULT 'flexible',
    notes TEXT NOT NULL DEFAULT '',
    earliest_start INTEGER,
    target_date INTEGER,
    deadline INTEGER,
    deadline_type TEXT NOT NULL DEFAULT 'unknown',
    progress_fraction REAL NOT NULL DEFAULT 0.0 CHECK (progress_fraction BETWEEN 0.0 AND 1.0),
    actual_effort_seconds INTEGER NOT NULL DEFAULT 0 CHECK (actual_effort_seconds >= 0),
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    archived_at INTEGER,
    deleted_at INTEGER,
    revision INTEGER NOT NULL DEFAULT 1
) STRICT;
CREATE INDEX ix_responsibilities_status ON responsibilities (status) WHERE deleted_at IS NULL;
CREATE INDEX ix_responsibilities_deadline ON responsibilities (deadline) WHERE deadline IS NOT NULL;
CREATE INDEX ix_responsibilities_parent ON responsibilities (parent_id);
CREATE INDEX ix_responsibilities_type ON responsibilities (type_id);
CREATE INDEX ix_responsibilities_category ON responsibilities (category_id);
CREATE INDEX ix_responsibilities_domain ON responsibilities (domain_id);
CREATE INDEX ix_responsibilities_updated ON responsibilities (updated_at);

CREATE TABLE responsibility_profiles (
    id TEXT PRIMARY KEY,
    responsibility_id TEXT NOT NULL REFERENCES responsibilities(id) ON DELETE CASCADE,
    name TEXT NOT NULL,
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    UNIQUE (responsibility_id, name)
) STRICT;

CREATE TABLE responsibility_profile_versions (
    id TEXT PRIMARY KEY,
    profile_id TEXT NOT NULL REFERENCES responsibility_profiles(id) ON DELETE CASCADE,
    version INTEGER NOT NULL CHECK (version > 0),
    payload TEXT NOT NULL,
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    UNIQUE (profile_id, version)
) STRICT;

CREATE TABLE responsibility_dependencies (
    id TEXT PRIMARY KEY,
    prerequisite_id TEXT NOT NULL REFERENCES responsibilities(id) ON DELETE CASCADE,
    dependent_id TEXT NOT NULL REFERENCES responsibilities(id) ON DELETE CASCADE,
    dependency_type TEXT NOT NULL DEFAULT 'finish_to_start',
    minimum_lag_seconds INTEGER NOT NULL DEFAULT 0,
    maximum_lag_seconds INTEGER,
    hard INTEGER NOT NULL DEFAULT 1 CHECK (hard IN (0, 1)),
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    CHECK (prerequisite_id <> dependent_id),
    UNIQUE (prerequisite_id, dependent_id, dependency_type)
) STRICT;
CREATE INDEX ix_resp_dependencies_dependent ON responsibility_dependencies (dependent_id);

CREATE TABLE responsibility_components (
    id TEXT PRIMARY KEY,
    responsibility_id TEXT NOT NULL REFERENCES responsibilities(id) ON DELETE CASCADE,
    name TEXT NOT NULL,
    weight REAL NOT NULL DEFAULT 1.0 CHECK (weight >= 0),
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    UNIQUE (responsibility_id, name)
) STRICT;

CREATE TABLE responsibility_metrics (
    id TEXT PRIMARY KEY,
    responsibility_id TEXT NOT NULL REFERENCES responsibilities(id) ON DELETE CASCADE,
    metric_key TEXT NOT NULL,
    metric_value REAL,
    unit TEXT NOT NULL DEFAULT '',
    availability TEXT NOT NULL DEFAULT 'unknown',
    provenance_source TEXT NOT NULL DEFAULT 'user',
    observed_at INTEGER,
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    UNIQUE (responsibility_id, metric_key)
) STRICT;

CREATE TABLE responsibility_notes (
    id TEXT PRIMARY KEY,
    responsibility_id TEXT NOT NULL REFERENCES responsibilities(id) ON DELETE CASCADE,
    body TEXT NOT NULL,
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    deleted_at INTEGER
) STRICT;
CREATE INDEX ix_responsibility_notes_responsibility ON responsibility_notes (responsibility_id);

CREATE TABLE responsibility_attachments (
    id TEXT PRIMARY KEY,
    responsibility_id TEXT NOT NULL REFERENCES responsibilities(id) ON DELETE CASCADE,
    file_name TEXT NOT NULL,
    mime_type TEXT NOT NULL DEFAULT 'application/octet-stream',
    size_bytes INTEGER NOT NULL DEFAULT 0 CHECK (size_bytes >= 0),
    storage_path TEXT NOT NULL UNIQUE,
    checksum TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    deleted_at INTEGER
) STRICT;
CREATE INDEX ix_responsibility_attachments_responsibility
    ON responsibility_attachments (responsibility_id);

-- ---------------------------------------------------------------------------
-- Projects, milestones, deliverables
-- ---------------------------------------------------------------------------
CREATE TABLE projects (
    id TEXT PRIMARY KEY,
    name TEXT NOT NULL,
    description TEXT NOT NULL DEFAULT '',
    status TEXT NOT NULL DEFAULT 'active',
    owner_id TEXT NOT NULL DEFAULT '',
    start_date INTEGER,
    target_date INTEGER,
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    archived_at INTEGER
) STRICT;
CREATE INDEX ix_projects_status ON projects (status);

CREATE TABLE milestones (
    id TEXT PRIMARY KEY,
    project_id TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    name TEXT NOT NULL,
    due_at INTEGER,
    status TEXT NOT NULL DEFAULT 'pending',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;
CREATE INDEX ix_milestones_project ON milestones (project_id, due_at);

CREATE TABLE deliverables (
    id TEXT PRIMARY KEY,
    project_id TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    milestone_id TEXT REFERENCES milestones(id) ON DELETE SET NULL,
    name TEXT NOT NULL,
    status TEXT NOT NULL DEFAULT 'pending',
    due_at INTEGER,
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;
CREATE INDEX ix_deliverables_project ON deliverables (project_id);

CREATE TABLE acceptance_criteria (
    id TEXT PRIMARY KEY,
    deliverable_id TEXT NOT NULL REFERENCES deliverables(id) ON DELETE CASCADE,
    description TEXT NOT NULL,
    satisfied INTEGER NOT NULL DEFAULT 0 CHECK (satisfied IN (0, 1)),
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;
CREATE INDEX ix_acceptance_criteria_deliverable ON acceptance_criteria (deliverable_id);

-- ---------------------------------------------------------------------------
-- Calendars, events, recurrence, availability, sessions
-- ---------------------------------------------------------------------------
CREATE TABLE calendars (
    id TEXT PRIMARY KEY,
    name TEXT NOT NULL,
    time_zone TEXT NOT NULL DEFAULT 'UTC',
    is_default INTEGER NOT NULL DEFAULT 0 CHECK (is_default IN (0, 1)),
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    archived_at INTEGER
) STRICT;
CREATE UNIQUE INDEX ux_calendars_single_default ON calendars (is_default) WHERE is_default = 1;

CREATE TABLE calendar_events (
    id TEXT PRIMARY KEY,
    calendar_id TEXT NOT NULL REFERENCES calendars(id) ON DELETE CASCADE,
    title TEXT NOT NULL CHECK (length(title) > 0),
    description TEXT NOT NULL DEFAULT '',
    starts_at INTEGER NOT NULL,
    ends_at INTEGER NOT NULL,
    all_day INTEGER NOT NULL DEFAULT 0 CHECK (all_day IN (0, 1)),
    location TEXT NOT NULL DEFAULT '',
    status TEXT NOT NULL DEFAULT 'confirmed',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    deleted_at INTEGER,
    revision INTEGER NOT NULL DEFAULT 1,
    CHECK (ends_at >= starts_at)
) STRICT;
CREATE INDEX ix_calendar_events_range ON calendar_events (calendar_id, starts_at, ends_at);
CREATE INDEX ix_calendar_events_deleted ON calendar_events (deleted_at);

CREATE TABLE recurrence_rules (
    id TEXT PRIMARY KEY,
    event_id TEXT NOT NULL REFERENCES calendar_events(id) ON DELETE CASCADE,
    frequency TEXT NOT NULL CHECK (frequency IN ('daily', 'weekly', 'monthly', 'yearly')),
    interval_count INTEGER NOT NULL DEFAULT 1 CHECK (interval_count > 0),
    by_day TEXT NOT NULL DEFAULT '',
    occurrence_count INTEGER CHECK (occurrence_count IS NULL OR occurrence_count > 0),
    until_at INTEGER,
    time_zone TEXT NOT NULL DEFAULT 'UTC',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;
CREATE INDEX ix_recurrence_rules_event ON recurrence_rules (event_id);

CREATE TABLE recurrence_exceptions (
    id TEXT PRIMARY KEY,
    rule_id TEXT NOT NULL REFERENCES recurrence_rules(id) ON DELETE CASCADE,
    original_start INTEGER NOT NULL,
    action TEXT NOT NULL CHECK (action IN ('cancelled', 'moved')),
    new_start INTEGER,
    new_end INTEGER,
    UNIQUE (rule_id, original_start)
) STRICT;

CREATE TABLE availability_windows (
    id TEXT PRIMARY KEY,
    calendar_id TEXT REFERENCES calendars(id) ON DELETE CASCADE,
    weekday INTEGER NOT NULL CHECK (weekday BETWEEN 1 AND 7),
    start_minute_of_day INTEGER NOT NULL CHECK (start_minute_of_day BETWEEN 0 AND 1440),
    end_minute_of_day INTEGER NOT NULL CHECK (end_minute_of_day BETWEEN 0 AND 1440),
    effective_from INTEGER,
    effective_to INTEGER,
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    CHECK (end_minute_of_day > start_minute_of_day)
) STRICT;
CREATE INDEX ix_availability_windows_calendar ON availability_windows (calendar_id, weekday);

CREATE TABLE time_constraints (
    id TEXT PRIMARY KEY,
    responsibility_id TEXT REFERENCES responsibilities(id) ON DELETE CASCADE,
    constraint_kind TEXT NOT NULL DEFAULT 'unavailable',
    starts_at INTEGER NOT NULL,
    ends_at INTEGER NOT NULL,
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    CHECK (ends_at > starts_at)
) STRICT;
CREATE INDEX ix_time_constraints_responsibility ON time_constraints (responsibility_id);

CREATE TABLE protected_windows (
    id TEXT PRIMARY KEY,
    calendar_id TEXT REFERENCES calendars(id) ON DELETE CASCADE,
    title TEXT NOT NULL,
    starts_at INTEGER NOT NULL,
    ends_at INTEGER NOT NULL,
    protection_level TEXT NOT NULL DEFAULT 'protected',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    CHECK (ends_at > starts_at)
) STRICT;
CREATE INDEX ix_protected_windows_range ON protected_windows (starts_at, ends_at);

CREATE TABLE planned_sessions (
    id TEXT PRIMARY KEY,
    responsibility_id TEXT NOT NULL REFERENCES responsibilities(id) ON DELETE CASCADE,
    starts_at INTEGER NOT NULL,
    ends_at INTEGER NOT NULL,
    planned_minutes INTEGER NOT NULL DEFAULT 0 CHECK (planned_minutes >= 0),
    status TEXT NOT NULL DEFAULT 'planned',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    CHECK (ends_at > starts_at)
) STRICT;
CREATE INDEX ix_planned_sessions_responsibility ON planned_sessions (responsibility_id, starts_at);

CREATE TABLE actual_sessions (
    id TEXT PRIMARY KEY,
    responsibility_id TEXT NOT NULL REFERENCES responsibilities(id) ON DELETE CASCADE,
    planned_session_id TEXT REFERENCES planned_sessions(id) ON DELETE SET NULL,
    started_at INTEGER NOT NULL,
    ended_at INTEGER,
    minutes INTEGER NOT NULL DEFAULT 0 CHECK (minutes >= 0),
    notes TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;
CREATE INDEX ix_actual_sessions_responsibility ON actual_sessions (responsibility_id, started_at);

CREATE TABLE plans (
    id TEXT PRIMARY KEY,
    name TEXT NOT NULL,
    status TEXT NOT NULL DEFAULT 'draft',
    solver_status TEXT NOT NULL DEFAULT 'feasible_heuristic',
    objective_value REAL,
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    archived_at INTEGER
) STRICT;

CREATE TABLE plan_entries (
    id TEXT PRIMARY KEY,
    plan_id TEXT NOT NULL REFERENCES plans(id) ON DELETE CASCADE,
    responsibility_id TEXT NOT NULL REFERENCES responsibilities(id) ON DELETE CASCADE,
    starts_at INTEGER NOT NULL,
    ends_at INTEGER NOT NULL,
    planned_minutes INTEGER NOT NULL DEFAULT 0 CHECK (planned_minutes >= 0),
    sequence INTEGER NOT NULL DEFAULT 0,
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    CHECK (ends_at > starts_at)
) STRICT;
CREATE INDEX ix_plan_entries_plan ON plan_entries (plan_id, sequence);
CREATE INDEX ix_plan_entries_responsibility ON plan_entries (responsibility_id);

CREATE TABLE schedule_revisions (
    id TEXT PRIMARY KEY,
    plan_id TEXT NOT NULL REFERENCES plans(id) ON DELETE CASCADE,
    revision INTEGER NOT NULL CHECK (revision > 0),
    reason TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    UNIQUE (plan_id, revision)
) STRICT;

CREATE TABLE reminders (
    id TEXT PRIMARY KEY,
    responsibility_id TEXT REFERENCES responsibilities(id) ON DELETE CASCADE,
    event_id TEXT REFERENCES calendar_events(id) ON DELETE CASCADE,
    remind_at INTEGER NOT NULL,
    channel TEXT NOT NULL DEFAULT 'in_app',
    status TEXT NOT NULL DEFAULT 'pending',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    CHECK ((responsibility_id IS NULL) <> (event_id IS NULL))
) STRICT;
CREATE INDEX ix_reminders_due ON reminders (remind_at) WHERE status = 'pending';

-- ---------------------------------------------------------------------------
-- Academics
-- ---------------------------------------------------------------------------
CREATE TABLE academic_terms (
    id TEXT PRIMARY KEY,
    name TEXT NOT NULL,
    starts_on INTEGER NOT NULL,
    ends_on INTEGER NOT NULL,
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    CHECK (ends_on >= starts_on)
) STRICT;

CREATE TABLE courses (
    id TEXT PRIMARY KEY,
    term_id TEXT REFERENCES academic_terms(id) ON DELETE SET NULL,
    code TEXT NOT NULL,
    title TEXT NOT NULL,
    instructor TEXT NOT NULL DEFAULT '',
    credits REAL NOT NULL DEFAULT 0.0 CHECK (credits >= 0),
    status TEXT NOT NULL DEFAULT 'active',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    archived_at INTEGER,
    revision INTEGER NOT NULL DEFAULT 1,
    UNIQUE (term_id, code)
) STRICT;
CREATE INDEX ix_courses_status ON courses (status);

CREATE TABLE grading_policies (
    id TEXT PRIMARY KEY,
    course_id TEXT NOT NULL REFERENCES courses(id) ON DELETE CASCADE,
    name TEXT NOT NULL,
    policy_type TEXT NOT NULL DEFAULT 'weighted',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    UNIQUE (course_id, name)
) STRICT;

CREATE TABLE grading_categories (
    id TEXT PRIMARY KEY,
    policy_id TEXT NOT NULL REFERENCES grading_policies(id) ON DELETE CASCADE,
    name TEXT NOT NULL,
    weight REAL NOT NULL DEFAULT 0.0 CHECK (weight >= 0),
    drop_lowest INTEGER NOT NULL DEFAULT 0 CHECK (drop_lowest >= 0),
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    UNIQUE (policy_id, name)
) STRICT;

CREATE TABLE grading_components (
    id TEXT PRIMARY KEY,
    category_id TEXT NOT NULL REFERENCES grading_categories(id) ON DELETE CASCADE,
    name TEXT NOT NULL,
    weight REAL NOT NULL DEFAULT 1.0 CHECK (weight >= 0),
    max_points REAL CHECK (max_points IS NULL OR max_points > 0),
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    UNIQUE (category_id, name)
) STRICT;

CREATE TABLE assessments (
    id TEXT PRIMARY KEY,
    course_id TEXT NOT NULL REFERENCES courses(id) ON DELETE CASCADE,
    title TEXT NOT NULL,
    kind TEXT NOT NULL DEFAULT 'other',
    due_at INTEGER,
    max_points REAL CHECK (max_points IS NULL OR max_points > 0),
    weight REAL NOT NULL DEFAULT 0.0 CHECK (weight >= 0),
    status TEXT NOT NULL DEFAULT 'planned',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    archived_at INTEGER
) STRICT;
CREATE INDEX ix_assessments_course ON assessments (course_id, due_at);

CREATE TABLE assessment_components (
    id TEXT PRIMARY KEY,
    assessment_id TEXT NOT NULL REFERENCES assessments(id) ON DELETE CASCADE,
    name TEXT NOT NULL,
    points_possible REAL NOT NULL DEFAULT 0.0 CHECK (points_possible >= 0),
    weight REAL NOT NULL DEFAULT 1.0 CHECK (weight >= 0),
    created_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;

CREATE TABLE assessment_attempts (
    id TEXT PRIMARY KEY,
    assessment_id TEXT NOT NULL REFERENCES assessments(id) ON DELETE CASCADE,
    attempt_number INTEGER NOT NULL CHECK (attempt_number > 0),
    started_at INTEGER,
    completed_at INTEGER,
    score REAL,
    status TEXT NOT NULL DEFAULT 'planned',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    UNIQUE (assessment_id, attempt_number)
) STRICT;

CREATE TABLE grade_records (
    id TEXT PRIMARY KEY,
    course_id TEXT NOT NULL REFERENCES courses(id) ON DELETE CASCADE,
    assessment_id TEXT REFERENCES assessments(id) ON DELETE SET NULL,
    attempt_id TEXT REFERENCES assessment_attempts(id) ON DELETE SET NULL,
    points_earned REAL NOT NULL DEFAULT 0.0,
    points_possible REAL NOT NULL DEFAULT 0.0 CHECK (points_possible >= 0),
    percentage REAL CHECK (percentage IS NULL OR percentage BETWEEN 0.0 AND 100.0),
    letter_grade TEXT NOT NULL DEFAULT '',
    recorded_at INTEGER NOT NULL DEFAULT (unixepoch()),
    created_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;
CREATE INDEX ix_grade_records_course ON grade_records (course_id, recorded_at);

CREATE TABLE recovery_policies (
    id TEXT PRIMARY KEY,
    course_id TEXT NOT NULL REFERENCES courses(id) ON DELETE CASCADE,
    name TEXT NOT NULL,
    description TEXT NOT NULL DEFAULT '',
    max_recovery_fraction REAL NOT NULL DEFAULT 0.0
        CHECK (max_recovery_fraction BETWEEN 0.0 AND 1.0),
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    UNIQUE (course_id, name)
) STRICT;

CREATE TABLE academic_goals (
    id TEXT PRIMARY KEY,
    course_id TEXT REFERENCES courses(id) ON DELETE CASCADE,
    term_id TEXT REFERENCES academic_terms(id) ON DELETE CASCADE,
    name TEXT NOT NULL,
    metric TEXT NOT NULL DEFAULT 'grade',
    target_value REAL NOT NULL,
    current_value REAL,
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    CHECK (course_id IS NOT NULL OR term_id IS NOT NULL)
) STRICT;

CREATE TABLE topics (
    id TEXT PRIMARY KEY,
    course_id TEXT NOT NULL REFERENCES courses(id) ON DELETE CASCADE,
    name TEXT NOT NULL,
    description TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    UNIQUE (course_id, name)
) STRICT;

CREATE TABLE topic_dependencies (
    topic_id TEXT NOT NULL REFERENCES topics(id) ON DELETE CASCADE,
    prerequisite_topic_id TEXT NOT NULL REFERENCES topics(id) ON DELETE CASCADE,
    PRIMARY KEY (topic_id, prerequisite_topic_id),
    CHECK (topic_id <> prerequisite_topic_id)
) STRICT;

CREATE TABLE assessment_topics (
    assessment_id TEXT NOT NULL REFERENCES assessments(id) ON DELETE CASCADE,
    topic_id TEXT NOT NULL REFERENCES topics(id) ON DELETE CASCADE,
    weight REAL NOT NULL DEFAULT 1.0 CHECK (weight >= 0),
    PRIMARY KEY (assessment_id, topic_id)
) STRICT;

CREATE TABLE mastery_observations (
    id TEXT PRIMARY KEY,
    topic_id TEXT NOT NULL REFERENCES topics(id) ON DELETE CASCADE,
    observed_at INTEGER NOT NULL,
    mastery REAL NOT NULL CHECK (mastery BETWEEN 0.0 AND 1.0),
    source TEXT NOT NULL DEFAULT 'user',
    created_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;
CREATE INDEX ix_mastery_observations_topic ON mastery_observations (topic_id, observed_at);

CREATE TABLE preparation_observations (
    id TEXT PRIMARY KEY,
    topic_id TEXT NOT NULL REFERENCES topics(id) ON DELETE CASCADE,
    observed_at INTEGER NOT NULL,
    preparation REAL NOT NULL CHECK (preparation BETWEEN 0.0 AND 1.0),
    source TEXT NOT NULL DEFAULT 'user',
    created_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;
CREATE INDEX ix_preparation_observations_topic ON preparation_observations (topic_id, observed_at);

-- ---------------------------------------------------------------------------
-- Metric and decision model definitions
-- ---------------------------------------------------------------------------
CREATE TABLE metric_definitions (
    id TEXT PRIMARY KEY,
    metric_key TEXT NOT NULL UNIQUE,
    name TEXT NOT NULL,
    unit TEXT NOT NULL DEFAULT '',
    direction TEXT NOT NULL DEFAULT 'higher_is_better',
    description TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;

CREATE TABLE benefit_models (
    id TEXT PRIMARY KEY,
    model_key TEXT NOT NULL UNIQUE,
    name TEXT NOT NULL,
    description TEXT NOT NULL DEFAULT '',
    formula TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;

CREATE TABLE duration_models (
    id TEXT PRIMARY KEY,
    model_key TEXT NOT NULL UNIQUE,
    name TEXT NOT NULL,
    description TEXT NOT NULL DEFAULT '',
    formula TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;

CREATE TABLE consequence_models (
    id TEXT PRIMARY KEY,
    model_key TEXT NOT NULL UNIQUE,
    name TEXT NOT NULL,
    description TEXT NOT NULL DEFAULT '',
    formula TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;

CREATE TABLE recovery_models (
    id TEXT PRIMARY KEY,
    model_key TEXT NOT NULL UNIQUE,
    name TEXT NOT NULL,
    description TEXT NOT NULL DEFAULT '',
    formula TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;

-- ---------------------------------------------------------------------------
-- Decisions
-- ---------------------------------------------------------------------------
CREATE TABLE decision_preferences (
    id TEXT PRIMARY KEY,
    name TEXT NOT NULL UNIQUE,
    description TEXT NOT NULL DEFAULT '',
    weight REAL NOT NULL DEFAULT 1.0 CHECK (weight >= 0),
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;

CREATE TABLE decision_runs (
    id TEXT PRIMARY KEY,
    question TEXT NOT NULL,
    status TEXT NOT NULL DEFAULT 'draft',
    solver_status TEXT NOT NULL DEFAULT 'feasible_heuristic',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    completed_at INTEGER
) STRICT;

CREATE TABLE decision_options (
    id TEXT PRIMARY KEY,
    run_id TEXT NOT NULL REFERENCES decision_runs(id) ON DELETE CASCADE,
    label TEXT NOT NULL,
    description TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    UNIQUE (run_id, label)
) STRICT;

CREATE TABLE decision_results (
    id TEXT PRIMARY KEY,
    run_id TEXT NOT NULL REFERENCES decision_runs(id) ON DELETE CASCADE,
    option_id TEXT NOT NULL REFERENCES decision_options(id) ON DELETE CASCADE,
    score REAL,
    score_rank INTEGER,
    rationale TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    UNIQUE (run_id, option_id)
) STRICT;

CREATE TABLE decision_explanations (
    id TEXT PRIMARY KEY,
    result_id TEXT NOT NULL REFERENCES decision_results(id) ON DELETE CASCADE,
    factor TEXT NOT NULL,
    contribution REAL NOT NULL DEFAULT 0.0,
    explanation TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;
CREATE INDEX ix_decision_explanations_result ON decision_explanations (result_id);

CREATE TABLE decision_assumptions (
    id TEXT PRIMARY KEY,
    run_id TEXT NOT NULL REFERENCES decision_runs(id) ON DELETE CASCADE,
    statement TEXT NOT NULL,
    confidence REAL NOT NULL DEFAULT 0.5 CHECK (confidence BETWEEN 0.0 AND 1.0),
    created_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;

-- ---------------------------------------------------------------------------
-- Resource allocation
-- ---------------------------------------------------------------------------
CREATE TABLE resource_budgets (
    id TEXT PRIMARY KEY,
    name TEXT NOT NULL,
    resource_kind TEXT NOT NULL DEFAULT 'time',
    total_amount REAL NOT NULL DEFAULT 0.0 CHECK (total_amount >= 0),
    unit TEXT NOT NULL DEFAULT 'minutes',
    period_start INTEGER,
    period_end INTEGER,
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;

CREATE TABLE allocation_runs (
    id TEXT PRIMARY KEY,
    name TEXT NOT NULL,
    status TEXT NOT NULL DEFAULT 'draft',
    solver_status TEXT NOT NULL DEFAULT 'feasible_heuristic',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    completed_at INTEGER
) STRICT;

CREATE TABLE allocation_entries (
    id TEXT PRIMARY KEY,
    run_id TEXT NOT NULL REFERENCES allocation_runs(id) ON DELETE CASCADE,
    responsibility_id TEXT REFERENCES responsibilities(id) ON DELETE SET NULL,
    budget_id TEXT REFERENCES resource_budgets(id) ON DELETE SET NULL,
    allocated_amount REAL NOT NULL DEFAULT 0.0 CHECK (allocated_amount >= 0),
    unit TEXT NOT NULL DEFAULT 'minutes',
    created_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;
CREATE INDEX ix_allocation_entries_run ON allocation_entries (run_id);

CREATE TABLE allocation_alternatives (
    id TEXT PRIMARY KEY,
    run_id TEXT NOT NULL REFERENCES allocation_runs(id) ON DELETE CASCADE,
    label TEXT NOT NULL,
    description TEXT NOT NULL DEFAULT '',
    score REAL,
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    UNIQUE (run_id, label)
) STRICT;

-- ---------------------------------------------------------------------------
-- Scenarios
-- ---------------------------------------------------------------------------
CREATE TABLE scenarios (
    id TEXT PRIMARY KEY,
    name TEXT NOT NULL,
    description TEXT NOT NULL DEFAULT '',
    base_plan_id TEXT REFERENCES plans(id) ON DELETE SET NULL,
    status TEXT NOT NULL DEFAULT 'draft',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;

CREATE TABLE scenario_changes (
    id TEXT PRIMARY KEY,
    scenario_id TEXT NOT NULL REFERENCES scenarios(id) ON DELETE CASCADE,
    entity_kind TEXT NOT NULL,
    entity_id TEXT NOT NULL,
    change_kind TEXT NOT NULL DEFAULT 'update',
    payload TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;
CREATE INDEX ix_scenario_changes_scenario ON scenario_changes (scenario_id);

CREATE TABLE scenario_results (
    id TEXT PRIMARY KEY,
    scenario_id TEXT NOT NULL REFERENCES scenarios(id) ON DELETE CASCADE,
    metric_key TEXT NOT NULL,
    metric_value REAL,
    solver_status TEXT NOT NULL DEFAULT 'feasible_heuristic',
    created_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;
CREATE INDEX ix_scenario_results_scenario ON scenario_results (scenario_id, metric_key);

CREATE TABLE scenario_plan_references (
    id TEXT PRIMARY KEY,
    scenario_id TEXT NOT NULL REFERENCES scenarios(id) ON DELETE CASCADE,
    plan_id TEXT NOT NULL REFERENCES plans(id) ON DELETE CASCADE,
    role TEXT NOT NULL DEFAULT 'result',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    UNIQUE (scenario_id, plan_id, role)
) STRICT;

-- ---------------------------------------------------------------------------
-- Coordination
-- ---------------------------------------------------------------------------
CREATE TABLE participants (
    id TEXT PRIMARY KEY,
    name TEXT NOT NULL,
    email TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    archived_at INTEGER
) STRICT;
CREATE UNIQUE INDEX ux_participants_email ON participants (email) WHERE email <> '';

CREATE TABLE participant_roles (
    id TEXT PRIMARY KEY,
    name TEXT NOT NULL UNIQUE,
    description TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;

CREATE TABLE participant_role_assignments (
    participant_id TEXT NOT NULL REFERENCES participants(id) ON DELETE CASCADE,
    role_id TEXT NOT NULL REFERENCES participant_roles(id) ON DELETE CASCADE,
    assigned_at INTEGER NOT NULL DEFAULT (unixepoch()),
    PRIMARY KEY (participant_id, role_id)
) STRICT;

CREATE TABLE participant_skills (
    id TEXT PRIMARY KEY,
    participant_id TEXT NOT NULL REFERENCES participants(id) ON DELETE CASCADE,
    skill TEXT NOT NULL,
    level INTEGER NOT NULL DEFAULT 1 CHECK (level BETWEEN 1 AND 5),
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    UNIQUE (participant_id, skill)
) STRICT;

CREATE TABLE participant_availability (
    id TEXT PRIMARY KEY,
    participant_id TEXT NOT NULL REFERENCES participants(id) ON DELETE CASCADE,
    starts_at INTEGER NOT NULL,
    ends_at INTEGER NOT NULL,
    status TEXT NOT NULL DEFAULT 'available',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    CHECK (ends_at > starts_at)
) STRICT;
CREATE INDEX ix_participant_availability_window ON participant_availability (participant_id, starts_at, ends_at);

CREATE TABLE coordination_requests (
    id TEXT PRIMARY KEY,
    title TEXT NOT NULL,
    description TEXT NOT NULL DEFAULT '',
    requested_by TEXT REFERENCES participants(id) ON DELETE SET NULL,
    starts_at INTEGER,
    ends_at INTEGER,
    status TEXT NOT NULL DEFAULT 'open',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    CHECK (starts_at IS NULL OR ends_at IS NULL OR ends_at > starts_at)
) STRICT;

CREATE TABLE coordination_responses (
    id TEXT PRIMARY KEY,
    request_id TEXT NOT NULL REFERENCES coordination_requests(id) ON DELETE CASCADE,
    participant_id TEXT NOT NULL REFERENCES participants(id) ON DELETE CASCADE,
    response TEXT NOT NULL DEFAULT 'pending',
    responded_at INTEGER,
    message TEXT NOT NULL DEFAULT '',
    UNIQUE (request_id, participant_id)
) STRICT;

CREATE TABLE meeting_requirements (
    id TEXT PRIMARY KEY,
    request_id TEXT NOT NULL REFERENCES coordination_requests(id) ON DELETE CASCADE,
    requirement_kind TEXT NOT NULL,
    value TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;
CREATE INDEX ix_meeting_requirements_request ON meeting_requirements (request_id);

CREATE TABLE resources (
    id TEXT PRIMARY KEY,
    name TEXT NOT NULL UNIQUE,
    kind TEXT NOT NULL DEFAULT 'room',
    capacity INTEGER NOT NULL DEFAULT 1 CHECK (capacity >= 1),
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    archived_at INTEGER
) STRICT;

CREATE TABLE resource_availability (
    id TEXT PRIMARY KEY,
    resource_id TEXT NOT NULL REFERENCES resources(id) ON DELETE CASCADE,
    starts_at INTEGER NOT NULL,
    ends_at INTEGER NOT NULL,
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    CHECK (ends_at > starts_at)
) STRICT;
CREATE INDEX ix_resource_availability_window ON resource_availability (resource_id, starts_at, ends_at);

CREATE TABLE coordination_groups (
    id TEXT PRIMARY KEY,
    name TEXT NOT NULL,
    description TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;

CREATE TABLE group_assignments (
    group_id TEXT NOT NULL REFERENCES coordination_groups(id) ON DELETE CASCADE,
    participant_id TEXT NOT NULL REFERENCES participants(id) ON DELETE CASCADE,
    assigned_at INTEGER NOT NULL DEFAULT (unixepoch()),
    PRIMARY KEY (group_id, participant_id)
) STRICT;

CREATE TABLE participant_assignments (
    id TEXT PRIMARY KEY,
    request_id TEXT NOT NULL REFERENCES coordination_requests(id) ON DELETE CASCADE,
    participant_id TEXT NOT NULL REFERENCES participants(id) ON DELETE CASCADE,
    role_id TEXT REFERENCES participant_roles(id) ON DELETE SET NULL,
    assigned_at INTEGER NOT NULL DEFAULT (unixepoch()),
    UNIQUE (request_id, participant_id)
) STRICT;

CREATE TABLE fairness_observations (
    id TEXT PRIMARY KEY,
    group_id TEXT REFERENCES coordination_groups(id) ON DELETE CASCADE,
    participant_id TEXT NOT NULL REFERENCES participants(id) ON DELETE CASCADE,
    metric_key TEXT NOT NULL,
    metric_value REAL NOT NULL,
    observed_at INTEGER NOT NULL,
    created_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;
CREATE INDEX ix_fairness_observations_group ON fairness_observations (group_id, observed_at);

CREATE TABLE duration_observations (
    id TEXT PRIMARY KEY,
    responsibility_id TEXT REFERENCES responsibilities(id) ON DELETE CASCADE,
    context_key TEXT NOT NULL DEFAULT '',
    observed_minutes REAL NOT NULL CHECK (observed_minutes >= 0),
    observed_at INTEGER NOT NULL,
    created_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;
CREATE INDEX ix_duration_observations_responsibility ON duration_observations (responsibility_id);

CREATE TABLE calibration_models (
    id TEXT PRIMARY KEY,
    model_key TEXT NOT NULL UNIQUE,
    name TEXT NOT NULL,
    description TEXT NOT NULL DEFAULT '',
    parameters TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;

CREATE TABLE calibration_proposals (
    id TEXT PRIMARY KEY,
    calibration_model_id TEXT NOT NULL REFERENCES calibration_models(id) ON DELETE CASCADE,
    proposed_at INTEGER NOT NULL DEFAULT (unixepoch()),
    status TEXT NOT NULL DEFAULT 'proposed',
    payload TEXT NOT NULL DEFAULT '',
    rationale TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;
CREATE INDEX ix_calibration_proposals_model ON calibration_proposals (calibration_model_id, status);
)sql";
}

const char* schemaV2Sql()
{
    // Additive only. Each statement adds a column that a repository record
    // needs; existing columns keep their meaning so migration 1 stays frozen.
    return R"sql(
ALTER TABLE responsibility_metrics ADD COLUMN metric_text TEXT;
ALTER TABLE responsibility_metrics ADD COLUMN provenance_author TEXT NOT NULL DEFAULT '';
ALTER TABLE responsibility_metrics ADD COLUMN model_version TEXT NOT NULL DEFAULT '';
ALTER TABLE responsibility_metrics ADD COLUMN overridden INTEGER NOT NULL DEFAULT 0;
ALTER TABLE responsibility_metrics ADD COLUMN revision INTEGER NOT NULL DEFAULT 1;

ALTER TABLE assessments ADD COLUMN classification TEXT NOT NULL DEFAULT '';
ALTER TABLE assessments ADD COLUMN category TEXT NOT NULL DEFAULT '';
ALTER TABLE assessments ADD COLUMN available_at INTEGER;
ALTER TABLE assessments ADD COLUMN preparation_minutes INTEGER NOT NULL DEFAULT 0;
ALTER TABLE assessments ADD COLUMN preparedness REAL;
ALTER TABLE assessments ADD COLUMN expected_percentage REAL;
ALTER TABLE assessments ADD COLUMN target_percentage REAL;
ALTER TABLE assessments ADD COLUMN ceiling_percentage REAL;
ALTER TABLE assessments ADD COLUMN recovery_policy_id TEXT REFERENCES recovery_policies(id) ON DELETE SET NULL;
ALTER TABLE assessments ADD COLUMN extra_credit INTEGER NOT NULL DEFAULT 0;
ALTER TABLE assessments ADD COLUMN recorded_score REAL;
ALTER TABLE assessments ADD COLUMN revision INTEGER NOT NULL DEFAULT 1;

ALTER TABLE grade_records ADD COLUMN exempt INTEGER NOT NULL DEFAULT 0;
ALTER TABLE grade_records ADD COLUMN extra_credit INTEGER NOT NULL DEFAULT 0;

ALTER TABLE scenarios ADD COLUMN baseline_revision INTEGER NOT NULL DEFAULT 0;
ALTER TABLE scenarios ADD COLUMN revision INTEGER NOT NULL DEFAULT 1;

ALTER TABLE scenario_changes ADD COLUMN field_name TEXT NOT NULL DEFAULT '';
ALTER TABLE scenario_changes ADD COLUMN old_value TEXT;
ALTER TABLE scenario_changes ADD COLUMN new_value TEXT;
ALTER TABLE scenario_changes ADD COLUMN value_kind TEXT NOT NULL DEFAULT 'text';

ALTER TABLE participants ADD COLUMN time_zone TEXT NOT NULL DEFAULT 'UTC';
ALTER TABLE participants ADD COLUMN email_visibility TEXT NOT NULL DEFAULT 'private';
ALTER TABLE participants ADD COLUMN contact_visibility TEXT NOT NULL DEFAULT 'private';
ALTER TABLE participants ADD COLUMN capacity_minutes INTEGER NOT NULL DEFAULT 0;
ALTER TABLE participants ADD COLUMN revision INTEGER NOT NULL DEFAULT 1;

ALTER TABLE participant_availability ADD COLUMN source TEXT NOT NULL DEFAULT 'manual';
ALTER TABLE participant_availability ADD COLUMN confirmed_at INTEGER;
ALTER TABLE participant_availability ADD COLUMN shareable INTEGER NOT NULL DEFAULT 1;
ALTER TABLE participant_availability ADD COLUMN privacy TEXT NOT NULL DEFAULT 'private';
ALTER TABLE participant_availability ADD COLUMN recurrence_descriptor TEXT NOT NULL DEFAULT '';
ALTER TABLE participant_availability ADD COLUMN revision INTEGER NOT NULL DEFAULT 1;

ALTER TABLE planned_sessions ADD COLUMN revision INTEGER NOT NULL DEFAULT 1;

ALTER TABLE actual_sessions ADD COLUMN progress_fraction REAL NOT NULL DEFAULT 0.0;
ALTER TABLE actual_sessions ADD COLUMN interrupted INTEGER NOT NULL DEFAULT 0;
ALTER TABLE actual_sessions ADD COLUMN outcome TEXT NOT NULL DEFAULT '';
ALTER TABLE actual_sessions ADD COLUMN updated_at INTEGER;
ALTER TABLE actual_sessions ADD COLUMN revision INTEGER NOT NULL DEFAULT 1;

ALTER TABLE decision_runs ADD COLUMN objective TEXT NOT NULL DEFAULT '';
ALTER TABLE decision_runs ADD COLUMN model_version TEXT NOT NULL DEFAULT '';
ALTER TABLE decision_runs ADD COLUMN assumptions_json TEXT NOT NULL DEFAULT '';
ALTER TABLE decision_runs ADD COLUMN revision INTEGER NOT NULL DEFAULT 1;

ALTER TABLE calibration_proposals ADD COLUMN supporting_observation_ids TEXT NOT NULL DEFAULT '';
ALTER TABLE calibration_proposals ADD COLUMN updated_at INTEGER;
ALTER TABLE calibration_proposals ADD COLUMN revision INTEGER NOT NULL DEFAULT 1;
)sql";
}

const char* schemaV3Sql()
{
    // Additive only. Migration 2 stays frozen.
    return R"sql(
ALTER TABLE calendar_events ADD COLUMN external_uid TEXT NOT NULL DEFAULT '';
ALTER TABLE calendar_events ADD COLUMN external_recurrence_id TEXT NOT NULL DEFAULT '';
ALTER TABLE calendar_events ADD COLUMN external_sequence INTEGER NOT NULL DEFAULT 0;
ALTER TABLE calendar_events ADD COLUMN external_last_modified TEXT NOT NULL DEFAULT '';
ALTER TABLE calendar_events ADD COLUMN external_dtstamp TEXT NOT NULL DEFAULT '';
ALTER TABLE calendar_events ADD COLUMN external_source TEXT NOT NULL DEFAULT '';
CREATE UNIQUE INDEX ux_calendar_events_external_identity
    ON calendar_events (calendar_id, external_uid, external_recurrence_id)
    WHERE external_uid <> '' AND deleted_at IS NULL;

ALTER TABLE responsibility_attachments ADD COLUMN content_kind TEXT NOT NULL DEFAULT 'external';
ALTER TABLE responsibility_attachments ADD COLUMN embedded_content BLOB;
ALTER TABLE responsibility_attachments ADD COLUMN updated_at INTEGER;
ALTER TABLE responsibility_attachments ADD COLUMN revision INTEGER NOT NULL DEFAULT 1;
CREATE INDEX ix_responsibility_attachments_deleted ON responsibility_attachments (deleted_at);
)sql";
}

const char* schemaV4Sql()
{
    // Additive only. Migration 3 stays frozen. Follow-ups are operational
    // obligations that outlive a single reminder: they carry an explicit state,
    // an optional recurrence and the timestamps of every state transition so a
    // restart can recover exactly what the user had already handled.
    return R"sql(
CREATE TABLE follow_ups (
    id TEXT PRIMARY KEY,
    responsibility_id TEXT NOT NULL REFERENCES responsibilities(id) ON DELETE CASCADE,
    origin_reminder_id TEXT REFERENCES reminders(id) ON DELETE SET NULL,
    title TEXT NOT NULL DEFAULT '',
    notes TEXT NOT NULL DEFAULT '',
    due_at INTEGER NOT NULL,
    state TEXT NOT NULL DEFAULT 'pending'
        CHECK (state IN ('pending', 'acknowledged', 'dismissed', 'completed')),
    recurrence TEXT NOT NULL DEFAULT ''
        CHECK (recurrence IN ('', 'daily', 'weekly', 'monthly')),
    recurrence_interval INTEGER NOT NULL DEFAULT 1 CHECK (recurrence_interval > 0),
    reminder_minutes INTEGER NOT NULL DEFAULT 0 CHECK (reminder_minutes >= 0),
    acknowledged_at INTEGER,
    dismissed_at INTEGER,
    completed_at INTEGER,
    rescheduled_from INTEGER,
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    revision INTEGER NOT NULL DEFAULT 1
) STRICT;
CREATE INDEX ix_follow_ups_due ON follow_ups (due_at) WHERE state IN ('pending', 'acknowledged');
CREATE INDEX ix_follow_ups_responsibility ON follow_ups (responsibility_id, due_at);
)sql";
}

const char* schemaV5Sql()
{
    // Additive only. Migration 4 stays frozen. These tables back the
    // coordination workflows: participant profiles, tutoring requests and
    // history, resources and their bookings, and the fairness ledger.
    return R"sql(
CREATE TABLE participant_commitments (
    id TEXT PRIMARY KEY,
    participant_id TEXT NOT NULL REFERENCES participants(id) ON DELETE CASCADE,
    description TEXT NOT NULL DEFAULT '',
    weekday INTEGER NOT NULL CHECK (weekday BETWEEN 1 AND 7),
    start_minute INTEGER NOT NULL CHECK (start_minute BETWEEN 0 AND 1439),
    end_minute INTEGER NOT NULL CHECK (end_minute BETWEEN 1 AND 1440),
    until_date TEXT NOT NULL DEFAULT '9999-12-31',
    negotiable INTEGER NOT NULL DEFAULT 0 CHECK (negotiable IN (0, 1)),
    approved_to_move INTEGER NOT NULL DEFAULT 0 CHECK (approved_to_move IN (0, 1)),
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    CHECK (end_minute > start_minute)
) STRICT;
CREATE INDEX ix_participant_commitments_participant ON participant_commitments (participant_id, weekday);

CREATE TABLE participant_preferences (
    participant_id TEXT PRIMARY KEY REFERENCES participants(id) ON DELETE CASCADE,
    max_weekly_sessions INTEGER NOT NULL DEFAULT 4 CHECK (max_weekly_sessions >= 0),
    preferred_subject TEXT NOT NULL DEFAULT '',
    interests TEXT NOT NULL DEFAULT '',
    updated_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;

CREATE TABLE student_requests (
    id TEXT PRIMARY KEY,
    student_id TEXT NOT NULL REFERENCES participants(id) ON DELETE CASCADE,
    subject TEXT NOT NULL CHECK (length(subject) > 0),
    preferred_minutes INTEGER NOT NULL DEFAULT 60 CHECK (preferred_minutes > 0),
    minimum_minutes INTEGER NOT NULL DEFAULT 30 CHECK (minimum_minutes > 0),
    status TEXT NOT NULL DEFAULT 'open' CHECK (status IN ('open', 'scheduled', 'canceled', 'completed')),
    notes TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    CHECK (minimum_minutes <= preferred_minutes)
) STRICT;
CREATE INDEX ix_student_requests_student ON student_requests (student_id, status);
CREATE UNIQUE INDEX ux_student_requests_one_open ON student_requests (student_id) WHERE status = 'open';

CREATE TABLE tutoring_assignments (
    id TEXT PRIMARY KEY,
    tutor_id TEXT NOT NULL REFERENCES participants(id) ON DELETE CASCADE,
    student_id TEXT NOT NULL REFERENCES participants(id) ON DELETE CASCADE,
    request_id TEXT REFERENCES student_requests(id) ON DELETE SET NULL,
    subject TEXT NOT NULL DEFAULT '',
    starts_at INTEGER NOT NULL,
    ends_at INTEGER NOT NULL,
    minutes INTEGER NOT NULL CHECK (minutes > 0),
    score REAL NOT NULL DEFAULT 0,
    state TEXT NOT NULL DEFAULT 'applied' CHECK (state IN ('applied', 'canceled', 'completed')),
    rationale TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    CHECK (ends_at > starts_at)
) STRICT;
CREATE INDEX ix_tutoring_assignments_pair ON tutoring_assignments (tutor_id, student_id, starts_at);
CREATE INDEX ix_tutoring_assignments_state ON tutoring_assignments (state, starts_at);

ALTER TABLE resources ADD COLUMN location TEXT NOT NULL DEFAULT '';
ALTER TABLE resources ADD COLUMN features TEXT NOT NULL DEFAULT '';
ALTER TABLE resources ADD COLUMN setup_minutes INTEGER NOT NULL DEFAULT 0;

CREATE TABLE resource_bookings (
    id TEXT PRIMARY KEY,
    resource_id TEXT NOT NULL REFERENCES resources(id) ON DELETE CASCADE,
    starts_at INTEGER NOT NULL,
    ends_at INTEGER NOT NULL,
    purpose TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    CHECK (ends_at > starts_at)
) STRICT;
CREATE INDEX ix_resource_bookings_window ON resource_bookings (resource_id, starts_at, ends_at);

ALTER TABLE coordination_groups ADD COLUMN leader_id TEXT REFERENCES participants(id) ON DELETE SET NULL;
)sql";
}

const char* schemaV6Sql()
{
    // Additive only. Migration 5 stays frozen. Appointments and deadlines are
    // distinct entities (PLAN 6.2): an appointment is a commitment at an
    // agreed time, while a deadline is a temporal condition on another subject.
    return R"sql(
CREATE TABLE appointments (
    id TEXT PRIMARY KEY,
    title TEXT NOT NULL CHECK (length(title) > 0),
    starts_at INTEGER NOT NULL,
    ends_at INTEGER NOT NULL,
    kind TEXT NOT NULL DEFAULT 'fixed' CHECK (kind IN ('fixed', 'negotiable')),
    location TEXT NOT NULL DEFAULT '',
    required_preparation_minutes INTEGER NOT NULL DEFAULT 0 CHECK (required_preparation_minutes >= 0),
    travel_minutes INTEGER NOT NULL DEFAULT 0 CHECK (travel_minutes >= 0),
    attendance_required INTEGER NOT NULL DEFAULT 1 CHECK (attendance_required IN (0, 1)),
    cancellation_notice_minutes INTEGER NOT NULL DEFAULT 0 CHECK (cancellation_notice_minutes >= 0),
    reschedulable INTEGER NOT NULL DEFAULT 0 CHECK (reschedulable IN (0, 1)),
    participant_inconvenience INTEGER NOT NULL DEFAULT 0 CHECK (participant_inconvenience >= 0),
    alternative_arrangements TEXT NOT NULL DEFAULT '',
    confirmation_state TEXT NOT NULL DEFAULT 'unknown'
        CHECK (confirmation_state IN ('unknown', 'unconfirmed', 'tentative', 'confirmed', 'declined')),
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch()),
    CHECK (ends_at >= starts_at)
) STRICT;
CREATE INDEX ix_appointments_time ON appointments (starts_at, ends_at);

CREATE TABLE appointment_participants (
    appointment_id TEXT NOT NULL REFERENCES appointments(id) ON DELETE CASCADE,
    participant_id TEXT NOT NULL,
    PRIMARY KEY (appointment_id, participant_id)
) STRICT;

CREATE TABLE deadlines (
    id TEXT PRIMARY KEY,
    label TEXT NOT NULL DEFAULT '',
    at INTEGER NOT NULL,
    kind TEXT NOT NULL DEFAULT 'unknown'
        CHECK (kind IN ('hard', 'soft', 'recurring', 'information-only', 'unknown')),
    subject_kind TEXT NOT NULL DEFAULT '',
    subject_id TEXT NOT NULL DEFAULT '',
    affects_eligibility INTEGER NOT NULL DEFAULT 0 CHECK (affects_eligibility IN (0, 1)),
    grace_minutes INTEGER CHECK (grace_minutes IS NULL OR grace_minutes >= 0),
    time_zone TEXT NOT NULL DEFAULT 'UTC',
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    updated_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;
CREATE INDEX ix_deadlines_at ON deadlines (at);
CREATE INDEX ix_deadlines_subject ON deadlines (subject_kind, subject_id);
)sql";
}

} // namespace equilorien::persistence
