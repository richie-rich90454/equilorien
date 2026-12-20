#include "Scheduling/Recurrence.h"

#include <algorithm>
#include <cstdint>

namespace equilorien::scheduling {

namespace {

bool isLeapYear(int year) { return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0); }

int daysInMonth(int year, int month)
{
    static constexpr int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month == 2 && isLeapYear(year)) {
        return 29;
    }
    if (month < 1 || month > 12) {
        return 30;
    }
    return kDays[month - 1];
}

bool containsWeekday(const std::vector<int>& weekdays, int weekday)
{
    return std::find(weekdays.begin(), weekdays.end(), weekday) != weekdays.end();
}

std::int64_t mondayOfWeek(core::LocalDate date) { return date.toEpochDays() - (date.isoWeekday() - 1); }

bool matches(const RecurrenceRule& rule, core::LocalDate start, core::LocalDate date)
{
    if (date < start) {
        return false;
    }
    switch (rule.frequency) {
    case RecurrenceFrequency::Daily: {
        const std::int64_t difference = date.toEpochDays() - start.toEpochDays();
        if (difference % rule.interval != 0) {
            return false;
        }
        return rule.weekdays.empty() || containsWeekday(rule.weekdays, date.isoWeekday());
    }
    case RecurrenceFrequency::Weekly: {
        const std::int64_t weeks = (mondayOfWeek(date) - mondayOfWeek(start)) / 7;
        if (weeks < 0 || weeks % rule.interval != 0) {
            return false;
        }
        const int weekday = date.isoWeekday();
        if (rule.weekdays.empty()) {
            return weekday == start.isoWeekday();
        }
        return containsWeekday(rule.weekdays, weekday);
    }
    case RecurrenceFrequency::Monthly: {
        const std::int64_t months =
            (static_cast<std::int64_t>(date.year) - start.year) * 12 + (date.month - start.month);
        if (months < 0 || months % rule.interval != 0) {
            return false;
        }
        const int targetDay = rule.monthlyDay > 0 ? rule.monthlyDay : start.day;
        return date.day == std::min(targetDay, daysInMonth(date.year, date.month));
    }
    case RecurrenceFrequency::Yearly: {
        const std::int64_t years = static_cast<std::int64_t>(date.year) - start.year;
        if (years < 0 || years % rule.interval != 0) {
            return false;
        }
        if (date.month != start.month) {
            return false;
        }
        return date.day == std::min(start.day, daysInMonth(date.year, date.month));
    }
    }
    return false;
}

} // namespace

core::Result<std::vector<RecurrenceOccurrence>> expandRecurrence(const RecurrenceRule& rule,
                                                                 core::LocalDate seriesStart, core::Duration length,
                                                                 const core::TimeZoneConverter& converter,
                                                                 const ExpansionLimits& limits)
{
    using core::ErrorCode;
    using core::makeError;

    if (rule.interval < 1) {
        return makeError(ErrorCode::InvalidArgument, "recurrence interval must be at least 1", "recurrence");
    }
    for (const int weekday : rule.weekdays) {
        if (weekday < 1 || weekday > 7) {
            return makeError(ErrorCode::InvalidArgument, "weekday must be in 1..7", "recurrence");
        }
    }
    if (length.isNegative()) {
        return makeError(ErrorCode::InvalidArgument, "occurrence length must not be negative", "recurrence");
    }
    if (!converter.isValidZone(rule.timeZoneId)) {
        return makeError(ErrorCode::NotFound, "unknown time zone '" + rule.timeZoneId + "'", "recurrence");
    }
    if (!limits.horizon && rule.countLimit <= 0) {
        return makeError(ErrorCode::InvalidArgument, "unbounded recurrence: provide a horizon or a count limit",
                         "recurrence");
    }

    std::optional<core::LocalDate> endDate;
    if (limits.horizon) {
        endDate = converter.toLocal(limits.horizon->end(), rule.timeZoneId).date;
    }
    if (rule.until) {
        endDate = endDate ? std::min(*endDate, *rule.until) : rule.until;
    }

    std::vector<RecurrenceOccurrence> occurrences;
    int generated = 0;
    for (core::LocalDate date = seriesStart; !endDate || date <= *endDate; date = date.addDays(1)) {
        if (!matches(rule, seriesStart, date)) {
            continue;
        }
        ++generated;
        if (generated > static_cast<int>(limits.maxOccurrences)) {
            return makeError(ErrorCode::ResourceExhausted,
                             "recurrence exceeded the occurrence cap of " + std::to_string(limits.maxOccurrences),
                             "recurrence");
        }

        const bool excluded = std::find(rule.exceptions.begin(), rule.exceptions.end(), date) != rule.exceptions.end();
        if (!excluded) {
            core::LocalDate target = date;
            bool moved = false;
            const auto override = rule.overrides.find(date);
            if (override != rule.overrides.end()) {
                target = override->second;
                moved = true;
            }
            const auto begin = converter.toInstant(core::ZonedDateTime{target, rule.timeOfDay, rule.timeZoneId});
            if (begin) {
                const core::Interval interval(*begin, *begin + length.value());
                const bool inHorizon = !limits.horizon || (interval.begin() < limits.horizon->end() &&
                                                           interval.end() > limits.horizon->begin());
                if (inHorizon) {
                    occurrences.push_back(RecurrenceOccurrence{date, interval, moved});
                }
            }
        }

        if (rule.countLimit > 0 && generated >= rule.countLimit) {
            break;
        }
    }

    std::stable_sort(occurrences.begin(), occurrences.end(),
                     [](const RecurrenceOccurrence& a, const RecurrenceOccurrence& b) {
                         return a.interval.begin() < b.interval.begin();
                     });
    return occurrences;
}

} // namespace equilorien::scheduling
