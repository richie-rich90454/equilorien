#include "Academics/Entities.h"

namespace equilorien::academics {

bool AcademicTerm::contains(core::LocalDate date) const
{
    if (starts.has_value() && date < *starts) {
        return false;
    }
    if (ends.has_value() && date > *ends) {
        return false;
    }
    return starts.has_value() || ends.has_value();
}

bool Assessment::isDue(core::Instant now) const
{
    return dueAt.has_value() && now >= *dueAt;
}

bool Assessment::isOverdue(core::Instant now) const
{
    return isDue(now) && !submittedAt.has_value() && !recordedScore.has_value();
}

std::optional<double> Assessment::recordedPercent() const
{
    if (!recordedScore.has_value() || !maxScore.hasValue() || maxScore.value() <= 0.0) {
        return std::nullopt;
    }
    return *recordedScore / maxScore.value() * 100.0;
}

} // namespace equilorien::academics
