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

} // namespace equilorien::persistence
