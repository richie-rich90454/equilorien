#include "Coordination/Availability.h"

#include "Coordination/TimeUtils.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <limits>
#include <string>

namespace equilorien::coordination {

namespace {

std::string lowered(std::string_view text)
{
    std::string result(text);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return result;
}

int restrictiveness(AvailabilityState state)
{
    switch (state) {
    case AvailabilityState::Unavailable: return 7;
    case AvailabilityState::Unconfirmed: return 6;
    case AvailabilityState::Negotiable: return 5;
    case AvailabilityState::Unknown: return 4;
    case AvailabilityState::Inconvenient: return 3;
    case AvailabilityState::Available: return 2;
    case AvailabilityState::Preferred: return 1;
    }
    return 4;
}

} // namespace

const char* toString(AvailabilityState state)
{
    switch (state) {
    case AvailabilityState::Available: return "available";
    case AvailabilityState::Preferred: return "preferred";
    case AvailabilityState::Inconvenient: return "inconvenient";
    case AvailabilityState::Negotiable: return "negotiable";
    case AvailabilityState::Unavailable: return "unavailable";
    case AvailabilityState::Unknown: return "unknown";
    case AvailabilityState::Unconfirmed: return "unconfirmed";
    }
    return "unknown";
}

std::optional<AvailabilityState> parseAvailabilityState(std::string_view text)
{
    const std::string value = lowered(text);
    if (value == "available" || value == "free" || value == "yes") {
        return AvailabilityState::Available;
    }
    if (value == "preferred" || value == "prefer" || value == "ideal") {
        return AvailabilityState::Preferred;
    }
    if (value == "inconvenient" || value == "inconvenience" || value == "not ideal") {
        return AvailabilityState::Inconvenient;
    }
    if (value == "negotiable" || value == "maybe" || value == "tentative-movable") {
        return AvailabilityState::Negotiable;
    }
    if (value == "unavailable" || value == "busy" || value == "blocked" || value == "no") {
        return AvailabilityState::Unavailable;
    }
    if (value == "unknown" || value == "unsure" || value == "not sure") {
        return AvailabilityState::Unknown;
    }
    if (value == "unconfirmed" || value == "tentative" || value == "not confirmed") {
        return AvailabilityState::Unconfirmed;
    }
    return std::nullopt;
}

const char* stateMeaning(AvailabilityState state)
{
    switch (state) {
    case AvailabilityState::Available: return "free and willing to meet";
    case AvailabilityState::Preferred: return "free and this time is liked";
    case AvailabilityState::Inconvenient: return "free, but the time is disliked";
    case AvailabilityState::Negotiable: return "blocked by a commitment that could move only with explicit approval";
    case AvailabilityState::Unavailable: return "blocked and not available";
    case AvailabilityState::Unknown: return "nothing is known; must not be treated as free";
    case AvailabilityState::Unconfirmed: return "declared but not confirmed; must not be treated as free";
    }
    return "unknown";
}

bool isSchedulingUsable(AvailabilityState state)
{
    return state == AvailabilityState::Available || state == AvailabilityState::Preferred
           || state == AvailabilityState::Inconvenient;
}

bool requiresApprovalToMove(AvailabilityState state)
{
    return state == AvailabilityState::Negotiable;
}

AvailabilityState combineAvailability(AvailabilityState left, AvailabilityState right)
{
    if (left == right) {
        return left;
    }
    // Preferred and Available are both usable; the preference is retained.
    if ((left == AvailabilityState::Preferred && right == AvailabilityState::Available)
        || (left == AvailabilityState::Available && right == AvailabilityState::Preferred)) {
        return AvailabilityState::Preferred;
    }
    return restrictiveness(left) >= restrictiveness(right) ? left : right;
}

double declaredStateBurden(AvailabilityState state)
{
    switch (state) {
    case AvailabilityState::Preferred: return 0.0;
    case AvailabilityState::Available: return 1.0;
    case AvailabilityState::Inconvenient: return 3.0;
    case AvailabilityState::Negotiable: return 4.0;
    case AvailabilityState::Unconfirmed: return 5.0;
    case AvailabilityState::Unknown: return 5.0;
    case AvailabilityState::Unavailable: return 6.0;
    }
    return 5.0;
}

const char* toString(AvailabilitySource source)
{
    switch (source) {
    case AvailabilitySource::ManualEntry: return "manual";
    case AvailabilitySource::TableImport: return "table";
    case AvailabilitySource::PastedMessage: return "pasted-message";
    case AvailabilitySource::ExternalIcs: return "external-ics";
    case AvailabilitySource::OfflineForm: return "offline-form";
    case AvailabilitySource::Api: return "api";
    }
    return "manual";
}

std::optional<AvailabilitySource> parseAvailabilitySource(std::string_view text)
{
    const std::string value = lowered(text);
    if (value == "manual") return AvailabilitySource::ManualEntry;
    if (value == "table") return AvailabilitySource::TableImport;
    if (value == "pasted-message") return AvailabilitySource::PastedMessage;
    if (value == "external-ics") return AvailabilitySource::ExternalIcs;
    if (value == "offline-form") return AvailabilitySource::OfflineForm;
    if (value == "api") return AvailabilitySource::Api;
    return std::nullopt;
}

const char* toString(PrivacyRestriction restriction)
{
    switch (restriction) {
    case PrivacyRestriction::Private: return "private";
    case PrivacyRestriction::OrganizerOnly: return "organizer-only";
    case PrivacyRestriction::SharedWithGroup: return "shared-with-group";
    case PrivacyRestriction::Public: return "public";
    }
    return "private";
}

std::optional<PrivacyRestriction> parsePrivacyRestriction(std::string_view text)
{
    const std::string value = lowered(text);
    if (value == "private") return PrivacyRestriction::Private;
    if (value == "organizer-only") return PrivacyRestriction::OrganizerOnly;
    if (value == "shared-with-group") return PrivacyRestriction::SharedWithGroup;
    if (value == "public") return PrivacyRestriction::Public;
    return std::nullopt;
}

std::vector<AvailabilityEntry> effectiveEntries(const AvailabilitySubmission& submission,
                                               const TimeZoneConverter& converter)
{
    std::vector<AvailabilityEntry> result = submission.entries;

    if (!submission.recurrence.empty()) {
        constexpr std::int64_t kMaxExpandedDays = 730;
        const std::int64_t span = submission.rangeEnd.toEpochDays() - submission.rangeBegin.toEpochDays();
        const std::int64_t days = std::clamp<std::int64_t>(span, 0, kMaxExpandedDays);
        for (std::int64_t offset = 0; offset <= days; ++offset) {
            const LocalDate date = submission.rangeBegin.addDays(offset);
            const int weekday = date.isoWeekday();
            for (const auto& window : submission.recurrence) {
                if (window.weekday != weekday) {
                    continue;
                }
                bool removed = false;
                std::optional<AvailabilityState> override;
                std::string overrideNote;
                for (const auto& exception : submission.exceptions) {
                    if (!(exception.date == date)) {
                        continue;
                    }
                    if (exception.removesRecurringWindow) {
                        removed = true;
                    } else {
                        override = exception.state;
                        overrideNote = exception.note;
                    }
                }
                if (removed) {
                    continue;
                }
                const Interval interval(instantAt(date, window.begin, converter, submission.timeZoneId),
                                        instantAt(date, window.end, converter, submission.timeZoneId));
                if (!isValidInterval(interval)) {
                    continue;
                }
                result.push_back(AvailabilityEntry{interval, override.value_or(AvailabilityState::Available),
                                                   override ? overrideNote : std::string{}, true});
            }
        }
    }

    if (!submission.confirmed) {
        for (auto& entry : result) {
            if (entry.state == AvailabilityState::Available || entry.state == AvailabilityState::Preferred
                || entry.state == AvailabilityState::Inconvenient
                || entry.state == AvailabilityState::Negotiable) {
                entry.state = AvailabilityState::Unconfirmed;
            }
        }
    }
    return result;
}

AvailabilityState stateAt(const std::vector<AvailabilitySubmission>& submissions, Interval interval,
                          const TimeZoneConverter& converter)
{
    AvailabilityState state = AvailabilityState::Unknown;
    bool any = false;
    for (const auto& submission : submissions) {
        for (const auto& entry : effectiveEntries(submission, converter)) {
            if (!covers(entry.interval, interval)) {
                continue;
            }
            state = any ? combineAvailability(state, entry.state) : entry.state;
            any = true;
        }
    }
    return any ? state : AvailabilityState::Unknown;
}

} // namespace equilorien::coordination
