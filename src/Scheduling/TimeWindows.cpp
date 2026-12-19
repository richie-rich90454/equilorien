#include "Scheduling/TimeWindows.h"

#include <algorithm>
#include <utility>

namespace equilorien::scheduling {

namespace {

bool isRepresentable(const Interval& interval)
{
    return !interval.isUnbounded() && !interval.isEmpty();
}

Instant later(Instant a, Instant b)
{
    return a < b ? b : a;
}

} // namespace

TimeWindowSet::TimeWindowSet(std::vector<Interval> intervals) : intervals_(std::move(intervals))
{
    normalise();
}

void TimeWindowSet::normalise()
{
    std::vector<Interval> cleaned;
    cleaned.reserve(intervals_.size());
    for (const auto& interval : intervals_) {
        if (isRepresentable(interval)) {
            cleaned.push_back(interval);
        }
    }
    std::sort(cleaned.begin(), cleaned.end(), [](const Interval& a, const Interval& b) {
        if (a.begin() != b.begin()) {
            return a.begin() < b.begin();
        }
        return a.end() < b.end();
    });

    intervals_.clear();
    for (const auto& interval : cleaned) {
        if (!intervals_.empty() && interval.begin() <= intervals_.back().end()) {
            if (interval.end() > intervals_.back().end()) {
                intervals_.back() = Interval(intervals_.back().begin(), interval.end());
            }
        } else {
            intervals_.push_back(interval);
        }
    }
}

void TimeWindowSet::add(Interval interval)
{
    intervals_.push_back(interval);
    normalise();
}

void TimeWindowSet::add(const TimeWindowSet& other)
{
    intervals_.insert(intervals_.end(), other.intervals_.begin(), other.intervals_.end());
    normalise();
}

void TimeWindowSet::remove(Interval interval)
{
    if (!isRepresentable(interval)) {
        return;
    }
    std::vector<Interval> next;
    for (const auto& window : intervals_) {
        auto pieces = window.subtract(interval);
        next.insert(next.end(), pieces.begin(), pieces.end());
    }
    intervals_ = std::move(next);
}

void TimeWindowSet::remove(const TimeWindowSet& other)
{
    for (const auto& interval : other.intervals_) {
        remove(interval);
    }
}

TimeWindowSet TimeWindowSet::intersection(const TimeWindowSet& other) const
{
    std::vector<Interval> result;
    std::size_t i = 0;
    std::size_t j = 0;
    while (i < intervals_.size() && j < other.intervals_.size()) {
        if (auto overlap = intervals_[i].intersection(other.intervals_[j])) {
            result.push_back(*overlap);
        }
        if (intervals_[i].end() < other.intervals_[j].end()) {
            ++i;
        } else {
            ++j;
        }
    }
    return TimeWindowSet(std::move(result));
}

TimeWindowSet TimeWindowSet::subtracted(const TimeWindowSet& other) const
{
    TimeWindowSet result = *this;
    result.remove(other);
    return result;
}

TimeWindowSet TimeWindowSet::clippedTo(Interval bounds) const
{
    return intersection(TimeWindowSet({bounds}));
}

TimeWindowSet TimeWindowSet::withMinimumLength(Duration minimum) const
{
    TimeWindowSet result;
    for (const auto& window : intervals_) {
        if (window.duration() >= minimum) {
            result.add(window);
        }
    }
    return result;
}

bool TimeWindowSet::contains(Instant point) const
{
    for (const auto& window : intervals_) {
        if (window.contains(point)) {
            return true;
        }
    }
    return false;
}

bool TimeWindowSet::contains(Interval interval) const
{
    if (!isRepresentable(interval)) {
        return false;
    }
    for (const auto& window : intervals_) {
        if (window.begin() <= interval.begin() && interval.end() <= window.end()) {
            return true;
        }
    }
    return false;
}

Duration TimeWindowSet::totalDuration() const
{
    Duration total;
    for (const auto& window : intervals_) {
        total += window.duration();
    }
    return total;
}

std::optional<Instant> TimeWindowSet::earliestFit(Duration length, Instant notBefore) const
{
    if (length <= Duration::zero()) {
        return notBefore;
    }
    for (const auto& window : intervals_) {
        const Instant start = later(window.begin(), notBefore);
        if (start + length.value() <= window.end()) {
            return start;
        }
    }
    return std::nullopt;
}

TimeWindowSet computeFreeWindows(const TimeWindowSet& availability,
                                 const std::vector<Interval>& busy,
                                 Duration minimumLength)
{
    TimeWindowSet free = availability;
    for (const auto& interval : busy) {
        free.remove(interval);
    }
    return free.withMinimumLength(minimumLength);
}

} // namespace equilorien::scheduling
