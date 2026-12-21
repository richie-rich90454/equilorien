#pragma once

namespace equilorien::persistence {

// SQL for schema version 1: one normalized relational schema covering the
// logical entities of the product specification.
[[nodiscard]] const char* schemaV1Sql();

// SQL for schema version 2: additive columns that back repository records
// (provenance, revisions, assessment/participant detail). Purely additive:
// no existing table, column or constraint is changed or removed.
[[nodiscard]] const char* schemaV2Sql();

// SQL for schema version 3: external calendar identity for reconciled ICS
// imports and attachment storage detail. Purely additive.
[[nodiscard]] const char* schemaV3Sql();

// SQL for schema version 4: follow-up tracking with recurrence and explicit
// acknowledgement/dismissal/completion states. Additive: no existing table
// changes.
[[nodiscard]] const char* schemaV4Sql();

// SQL for schema version 5: coordination profiles (recurring commitments,
// tutoring preferences, student requests, assignment history, resources with
// bookings and group leaders). Additive: no existing table, column or
// constraint is changed or removed.
[[nodiscard]] const char* schemaV5Sql();

// SQL for schema version 6: appointments and deadlines as distinct entities
// (PLAN 6.2). Additive: no existing table, column or constraint is changed.
[[nodiscard]] const char* schemaV6Sql();

} // namespace equilorien::persistence
