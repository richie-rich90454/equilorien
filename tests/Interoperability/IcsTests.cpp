#include "TestHarness.h"

#include "Core/Time.h"
#include "Interoperability/Ics.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

using namespace equilorien::interoperability;
namespace core = equilorien::core;

namespace {

class TestZoneConverter : public core::TimeZoneConverter {
public:
    [[nodiscard]] std::optional<core::Instant> toInstant(const core::ZonedDateTime& local) const override
    {
        if (!isValidZone(local.timeZoneId)) {
            return std::nullopt;
        }
        const std::int64_t offset = local.timeZoneId == "Europe/Berlin" ? 3600 : 0;
        const std::int64_t seconds = local.date.toEpochDays() * 86400 + local.time.hour * 3600
            + local.time.minute * 60 + local.time.second - offset;
        return core::Instant(std::chrono::seconds(seconds));
    }

    [[nodiscard]] core::ZonedDateTime toLocal(core::Instant instant, const std::string& timeZoneId) const override
    {
        const std::int64_t offset = timeZoneId == "Europe/Berlin" ? 3600 : 0;
        const std::int64_t seconds = instant.time_since_epoch().count() + offset;
        const std::int64_t days = core::floorDiv(seconds, 86400);
        const std::int64_t remainder = seconds - days * 86400;
        return core::ZonedDateTime{core::LocalDate::fromEpochDays(days),
                                   core::LocalTime{static_cast<int>(remainder / 3600),
                                                   static_cast<int>((remainder % 3600) / 60),
                                                   static_cast<int>(remainder % 60)},
                                   timeZoneId};
    }

    [[nodiscard]] bool isValidZone(const std::string& timeZoneId) const override
    {
        return timeZoneId == "Europe/Berlin" || timeZoneId == "UTC";
    }
};

std::string calendar(const std::string& body)
{
    return "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Test//EN\r\n" + body + "END:VCALENDAR\r\n";
}

std::string event(const std::string& body)
{
    return "BEGIN:VEVENT\r\n" + body + "END:VEVENT\r\n";
}

} // namespace

TEST(icsUnfoldsFoldedLines)
{
    const std::string text = "SUMMARY:hello\r\n world\r\nDESCRIPTION:one\r\n\ttwo\r\n";
    const std::vector<std::string> lines = unfoldIcsLines(text);
    EXPECT_EQ(lines.size(), std::size_t{2});
    if (lines.size() == 2) {
        EXPECT_EQ(lines[0], std::string("SUMMARY:helloworld"));
        EXPECT_EQ(lines[1], std::string("DESCRIPTION:onetwo"));
    }
}

TEST(icsFoldsLongLinesAtUtf8Boundaries)
{
    const std::string logical = "SUMMARY:" + std::string(100, 'x') + "\xC3\xA9";
    const std::string folded = foldIcsLine(logical);
    EXPECT_TRUE(folded.find("\r\n ") != std::string::npos);

    std::size_t start = 0;
    while (start <= folded.size()) {
        const std::size_t end = folded.find("\r\n", start);
        const std::string piece = folded.substr(start, end == std::string::npos ? std::string::npos : end - start);
        EXPECT_TRUE(piece.size() <= 75);
        if (end == std::string::npos) {
            break;
        }
        start = end + 2;
    }

    const std::vector<std::string> unfolded = unfoldIcsLines(folded + "\r\n");
    EXPECT_EQ(unfolded.size(), std::size_t{1});
    if (unfolded.size() == 1) {
        EXPECT_EQ(unfolded[0], logical);
    }
}

TEST(icsEscapesText)
{
    const std::string raw = "a,b;c\\d\ne";
    const std::string escaped = escapeIcsText(raw);
    EXPECT_EQ(escaped, std::string("a\\,b\\;c\\\\d\\ne"));
    EXPECT_EQ(unescapeIcsText(escaped), raw);
}

TEST(icsImportsAllDayEvent)
{
    const std::string text = calendar(event("UID:all-day-1\r\nDTSTAMP:20240101T000000Z\r\n"
                                            "DTSTART;VALUE=DATE:20240115\r\nSUMMARY:Holiday\r\n"));
    const auto imported = importIcs(text);
    EXPECT_TRUE(imported.hasValue());
    if (!imported.hasValue()) {
        return;
    }
    EXPECT_FALSE(imported.value().hasErrors());
    EXPECT_EQ(imported.value().events.size(), std::size_t{1});
    if (!imported.value().events.empty()) {
        const IcsEvent& parsed = imported.value().events[0];
        EXPECT_TRUE(parsed.start.dateOnly);
        EXPECT_EQ(parsed.start.date, (core::LocalDate{2024, 1, 15}));
        EXPECT_FALSE(parsed.start.instant.has_value());
        EXPECT_EQ(parsed.summary, std::string("Holiday"));
    }
}

TEST(icsResolvesTzidEvent)
{
    TestZoneConverter converter;
    IcsImportOptions options;
    options.timeZoneConverter = &converter;

    const std::string text = calendar(event("UID:tz-1\r\nDTSTAMP:20240101T000000Z\r\n"
                                            "DTSTART;TZID=Europe/Berlin:20240115T090000\r\n"
                                            "DTEND;TZID=Europe/Berlin:20240115T100000\r\nSUMMARY:Standup\r\n"));
    const auto imported = importIcs(text, options);
    EXPECT_TRUE(imported.hasValue());
    if (!imported.hasValue() || imported.value().events.empty()) {
        return;
    }
    EXPECT_FALSE(imported.value().hasErrors());
    const IcsDateTime& start = imported.value().events[0].start;
    EXPECT_EQ(start.timeZoneId, std::string("Europe/Berlin"));
    EXPECT_TRUE(start.instant.has_value());
    const std::int64_t expected = core::LocalDate{2024, 1, 15}.toEpochDays() * 86400 + 8 * 3600;
    if (start.instant.has_value()) {
        EXPECT_EQ(start.instant->time_since_epoch().count(), expected);
    }
}

TEST(icsUnknownTzidIsReportedNotAssumedUtc)
{
    TestZoneConverter converter;
    IcsImportOptions options;
    options.timeZoneConverter = &converter;

    const std::string text = calendar(event("UID:tz-unknown\r\nDTSTAMP:20240101T000000Z\r\n"
                                            "DTSTART;TZID=Mars/Olympus:20240115T090000\r\nSUMMARY:Mars\r\n"));
    const auto imported = importIcs(text, options);
    EXPECT_TRUE(imported.hasValue());
    if (!imported.hasValue() || imported.value().events.empty()) {
        return;
    }
    EXPECT_TRUE(imported.value().hasErrors());
    EXPECT_FALSE(imported.value().events[0].start.instant.has_value());
    bool reported = false;
    for (const IcsDiagnostic& diagnostic : imported.value().diagnostics) {
        if (diagnostic.message.find("unknown time zone") != std::string::npos) {
            reported = true;
        }
    }
    EXPECT_TRUE(reported);
}

TEST(icsPreservesRecurrenceWithExdate)
{
    TestZoneConverter converter;
    IcsImportOptions options;
    options.timeZoneConverter = &converter;

    const std::string text = calendar(event(
        "UID:recurring-1\r\nDTSTAMP:20240101T000000Z\r\n"
        "DTSTART;TZID=Europe/Berlin:20240115T090000\r\n"
        "RRULE:FREQ=WEEKLY;COUNT=3;BYHOUR=9\r\n"
        "EXDATE;TZID=Europe/Berlin:20240122T090000,20240129T090000\r\n"
        "RECURRENCE-ID;TZID=Europe/Berlin:20240122T090000\r\n"
        "SUMMARY:Weekly\r\n"));
    const auto imported = importIcs(text, options);
    EXPECT_TRUE(imported.hasValue());
    if (!imported.hasValue() || imported.value().events.empty()) {
        return;
    }
    const IcsEvent& parsed = imported.value().events[0];
    EXPECT_EQ(parsed.recurrenceRules.size(), std::size_t{1});
    if (!parsed.recurrenceRules.empty()) {
        EXPECT_EQ(parsed.recurrenceRules[0].frequency, std::string("WEEKLY"));
        EXPECT_EQ(parsed.recurrenceRules[0].unsupportedParts.size(), std::size_t{1});
        if (!parsed.recurrenceRules[0].unsupportedParts.empty()) {
            EXPECT_EQ(parsed.recurrenceRules[0].unsupportedParts[0], std::string("BYHOUR"));
        }
    }
    EXPECT_TRUE(std::find(parsed.unsupportedParts.begin(), parsed.unsupportedParts.end(),
                          std::string("RRULE:BYHOUR")) != parsed.unsupportedParts.end());
    EXPECT_EQ(parsed.exceptionDates.size(), std::size_t{1});
    if (!parsed.exceptionDates.empty()) {
        EXPECT_EQ(parsed.exceptionDates[0].dates.size(), std::size_t{2});
    }
    EXPECT_TRUE(parsed.recurrenceId.has_value());
}

TEST(icsReimportDoesNotDuplicate)
{
    const std::string text = calendar(event("UID:dup-1\r\nDTSTAMP:20240101T000000Z\r\n"
                                            "DTSTART:20240115T090000Z\r\nSUMMARY:One\r\n"));
    const auto first = importIcs(text);
    EXPECT_TRUE(first.hasValue());
    if (!first.hasValue()) {
        return;
    }
    std::vector<IcsExistingRecord> existing;
    for (const IcsEvent& parsed : first.value().events) {
        existing.push_back({parsed.uid, parsed.sequence, parsed.lastModified, parsed.dtstamp, parsed.source,
                            parsed.recurrenceId ? parsed.recurrenceId->property.value : std::string{}});
    }

    const auto second = importIcs(text);
    EXPECT_TRUE(second.hasValue());
    if (second.hasValue()) {
        const std::vector<IcsReconciledEvent> reconciled = reconcileIcs(second.value().events, existing);
        EXPECT_EQ(reconciled.size(), std::size_t{1});
        if (!reconciled.empty()) {
            EXPECT_TRUE(reconciled[0].action == IcsReconcileAction::Skip);
        }
    }

    const std::string updated = calendar(event("UID:dup-1\r\nSEQUENCE:1\r\nDTSTAMP:20240102T000000Z\r\n"
                                               "DTSTART:20240115T090000Z\r\nSUMMARY:One changed\r\n"));
    const auto third = importIcs(updated);
    EXPECT_TRUE(third.hasValue());
    if (third.hasValue()) {
        const std::vector<IcsReconciledEvent> reconciled = reconcileIcs(third.value().events, existing);
        EXPECT_EQ(reconciled.size(), std::size_t{1});
        if (!reconciled.empty()) {
            EXPECT_TRUE(reconciled[0].action == IcsReconcileAction::Update);
        }
    }

    const std::string twice = calendar(event("UID:dup-2\r\nDTSTAMP:20240101T000000Z\r\n"
                                             "DTSTART:20240115T090000Z\r\nSUMMARY:Twice\r\n")
        + event("UID:dup-2\r\nDTSTAMP:20240101T000000Z\r\nDTSTART:20240115T090000Z\r\nSUMMARY:Twice\r\n"));
    const auto batch = importIcs(twice);
    EXPECT_TRUE(batch.hasValue());
    if (batch.hasValue()) {
        const std::vector<IcsReconciledEvent> reconciled = reconcileIcs(batch.value().events, {});
        EXPECT_EQ(reconciled.size(), std::size_t{2});
        if (reconciled.size() == 2) {
            EXPECT_TRUE(reconciled[0].action == IcsReconcileAction::Create);
            EXPECT_TRUE(reconciled[1].action == IcsReconcileAction::Skip);
        }
    }
}

TEST(icsMalformedInputIsReported)
{
    const std::string badDate = calendar(event("UID:bad-1\r\nDTSTAMP:20240101T000000Z\r\n"
                                               "DTSTART:20241301T090000\r\nSUMMARY:Bad\r\n"));
    const auto first = importIcs(badDate);
    EXPECT_TRUE(first.hasValue());
    if (first.hasValue()) {
        EXPECT_TRUE(first.value().hasErrors());
    }

    const std::string unterminated = "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nUID:x\r\n"
                                     "DTSTART:20240115T090000Z\r\nSUMMARY:Open\r\n";
    const auto second = importIcs(unterminated);
    EXPECT_TRUE(second.hasValue());
    if (second.hasValue()) {
        EXPECT_TRUE(second.value().hasErrors());
    }

    const std::string garbage = "this is not a content line\r\n";
    const auto third = importIcs(garbage);
    EXPECT_TRUE(third.hasValue());
    if (third.hasValue()) {
        EXPECT_TRUE(third.value().hasErrors());
    }
}

TEST(icsRoundTrip)
{
    TestZoneConverter converter;
    IcsImportOptions options;
    options.timeZoneConverter = &converter;

    const std::string longSummary(120, 's');
    const std::string text = calendar(
        event("UID:round-1\r\nDTSTAMP:20240101T000000Z\r\n"
              "DTSTART;TZID=Europe/Berlin:20240115T090000\r\n"
              "DTEND;TZID=Europe/Berlin:20240115T100000\r\n"
              "SUMMARY:" + longSummary + "\r\n"
              "DESCRIPTION:Line one\\nLine two\r\n"
              "LOCATION:Room 1\\, Building A\r\n")
        + event("UID:round-2\r\nDTSTAMP:20240102T000000Z\r\n"
                "DTSTART;VALUE=DATE:20240120\r\nSUMMARY:All day\r\n"));

    const auto first = importIcs(text, options);
    EXPECT_TRUE(first.hasValue());
    if (!first.hasValue()) {
        return;
    }
    EXPECT_FALSE(first.value().hasErrors());
    EXPECT_EQ(first.value().events.size(), std::size_t{2});

    const std::string exported = exportIcs(first.value().events);
    std::size_t start = 0;
    while (start <= exported.size()) {
        const std::size_t end = exported.find("\r\n", start);
        if (end == std::string::npos) {
            break;
        }
        EXPECT_TRUE(end - start <= 75);
        start = end + 2;
    }

    const auto second = importIcs(exported, options);
    EXPECT_TRUE(second.hasValue());
    if (!second.hasValue()) {
        return;
    }
    EXPECT_FALSE(second.value().hasErrors());
    EXPECT_EQ(second.value().events.size(), std::size_t{2});
    if (second.value().events.size() == 2 && first.value().events.size() == 2) {
        EXPECT_EQ(second.value().events[0].uid, first.value().events[0].uid);
        EXPECT_EQ(second.value().events[0].summary, first.value().events[0].summary);
        EXPECT_TRUE(second.value().events[0].start == first.value().events[0].start);
        EXPECT_TRUE(second.value().events[0].end == first.value().events[0].end);
        EXPECT_EQ(second.value().events[0].description, first.value().events[0].description);
        EXPECT_EQ(second.value().events[0].location, first.value().events[0].location);
        EXPECT_TRUE(second.value().events[1].start.dateOnly);
        EXPECT_EQ(second.value().events[1].start.date, first.value().events[1].start.date);
    }
}

TEST(icsUnknownPropertiesArePreserved)
{
    const std::string text = calendar(event("UID:unknown-1\r\nDTSTAMP:20240101T000000Z\r\n"
                                            "DTSTART:20240115T090000Z\r\n"
                                            "X-CUSTOM;X-PARAM=value:some data\r\nSUMMARY:With extra\r\n"));
    const auto imported = importIcs(text);
    EXPECT_TRUE(imported.hasValue());
    if (!imported.hasValue() || imported.value().events.empty()) {
        return;
    }
    const IcsEvent& parsed = imported.value().events[0];
    EXPECT_EQ(parsed.unknownProperties.size(), std::size_t{1});
    if (!parsed.unknownProperties.empty()) {
        EXPECT_EQ(parsed.unknownProperties[0].name, std::string("X-CUSTOM"));
        EXPECT_TRUE(parsed.unknownProperties[0].hasParameter("X-PARAM"));
    }

    const std::string exported = exportIcs(imported.value().events);
    EXPECT_TRUE(exported.find("X-CUSTOM;X-PARAM=value:some data") != std::string::npos);
}

TEST(icsRecurrenceOverridesReconcileSeparately)
{
    // The master event and one overridden occurrence share a UID; only
    // RECURRENCE-ID distinguishes them.
    const std::string text = calendar(
        event("UID:series-1\r\nDTSTAMP:20240101T000000Z\r\nDTSTART:20240115T090000Z\r\nSUMMARY:Weekly\r\n")
        + event("UID:series-1\r\nRECURRENCE-ID:20240122T090000Z\r\nSEQUENCE:1\r\n"
                "DTSTAMP:20240102T000000Z\r\nDTSTART:20240122T110000Z\r\nSUMMARY:Weekly moved\r\n"));
    const auto parsed = importIcs(text);
    EXPECT_TRUE(parsed.hasValue());
    if (!parsed.hasValue()) {
        return;
    }
    EXPECT_EQ(parsed.value().events.size(), std::size_t{2});

    std::vector<IcsExistingRecord> existing;
    for (const IcsEvent& imported : parsed.value().events) {
        IcsExistingRecord record;
        record.uid = imported.uid;
        record.sequence = imported.sequence;
        record.lastModified = imported.lastModified;
        record.dtstamp = imported.dtstamp;
        record.source = imported.source;
        record.recurrenceId = imported.recurrenceId ? imported.recurrenceId->property.value : std::string{};
        existing.push_back(record);
    }

    const std::vector<IcsReconciledEvent> reconciled = reconcileIcs(parsed.value().events, existing);
    EXPECT_EQ(reconciled.size(), std::size_t{2});
    if (reconciled.size() == 2) {
        EXPECT_TRUE(reconciled[0].action == IcsReconcileAction::Skip);
        EXPECT_TRUE(reconciled[1].action == IcsReconcileAction::Skip);
    }

    // A newer override updates only that occurrence.
    const auto changed = importIcs(calendar(
        event("UID:series-1\r\nRECURRENCE-ID:20240122T090000Z\r\nSEQUENCE:2\r\n"
              "DTSTAMP:20240103T000000Z\r\nDTSTART:20240122T120000Z\r\nSUMMARY:Weekly moved again\r\n")));
    EXPECT_TRUE(changed.hasValue());
    if (changed.hasValue()) {
        const auto result = reconcileIcs(changed.value().events, existing);
        EXPECT_EQ(result.size(), std::size_t{1});
        if (!result.empty()) {
            EXPECT_TRUE(result[0].action == IcsReconcileAction::Update);
        }
    }
}
