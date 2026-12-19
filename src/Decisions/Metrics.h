#pragma once

#include "Decisions/Models.h"

namespace equilorien::decisions {

// Registry lookups. metricRegistry() itself is declared in Models.h.
//
// Every MetricKind has exactly one definition. The semantic type names the
// mathematical nature of the quantity (duration, probability, ordinal, ...),
// so two metrics are never interchangeable merely because both are numbers.
[[nodiscard]] const MetricDefinition* findMetricDefinition(MetricKind kind);

// True only when the metric has a cardinal meaning that can be compared across
// responsibilities without domain-specific normalization. It says nothing
// about whether trading it against another metric is acceptable: that always
// requires an explicit user preference.
[[nodiscard]] bool isComparableAcrossDomains(MetricKind kind);

} // namespace equilorien::decisions
