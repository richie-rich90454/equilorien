#pragma once

#include "Core/Time.h"
#include "Core/Types.h"

#include <optional>
#include <vector>

namespace equilorien::scheduling {

using core::Duration;
using core::Instant;
using core::Interval;

// A normalised set of half-open intervals: sorted, non-overlapping and with
// adjacent intervals merged. Unbounded intervals are not representable in a
// set and are ignored on insertion.
class TimeWindowSet {
public:
    TimeWindowSet() = default;
    explicit TimeWindowSet(std::vector<Interval> intervals);

    [[nodiscard]] const std::vector<Interval>& intervals() const noexcept { return intervals_; }
    [[nodiscard]] bool empty() const noexcept { return intervals_.empty(); }

    void add(Interval interval);
    void add(const TimeWindowSet& other);
    void remove(Interval interval);
    void remove(const TimeWindowSet& other);

    [[nodiscard]] TimeWindowSet intersection(const TimeWindowSet& other) const;
    [[nodiscard]] TimeWindowSet subtracted(const TimeWindowSet& other) const;
    [[nodiscard]] TimeWindowSet clippedTo(Interval bounds) const;
    [[nodiscard]] TimeWindowSet withMinimumLength(Duration minimum) const;

    [[nodiscard]] bool contains(Instant point) const;
    [[nodiscard]] bool contains(Interval interval) const;
    [[nodiscard]] Duration totalDuration() const;

    // Earliest begin >= notBefore such that [begin, begin + length) lies inside
    // a single window.
    [[nodiscard]] std::optional<Instant> earliestFit(Duration length, Instant notBefore) const;

private:
    void normalise();

    std::vector<Interval> intervals_;
};

// Availability minus every busy interval, then discarding windows shorter than
// minimumLength. This is the single definition of "free time" used by the
// scheduler, the validator and repair.
[[nodiscard]] TimeWindowSet computeFreeWindows(const TimeWindowSet& availability,
                                               const std::vector<Interval>& busy,
                                               Duration minimumLength);

} // namespace equilorien::scheduling
