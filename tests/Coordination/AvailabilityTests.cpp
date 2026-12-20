#include "TestHarness.h"
#include "TestHelpers.h"

#include "Coordination/AvailabilityPackage.h"
#include "Coordination/Ingestion.h"
#include "Coordination/OfflineForm.h"

#include <algorithm>
#include <cctype>
#include <string>

using namespace equilorien::coordination;
using namespace equilorien::coordination::test;
namespace core = equilorien::core;

TEST(availability_state_semantics)
{
    EXPECT_TRUE(isSchedulingUsable(AvailabilityState::Available));
    EXPECT_TRUE(isSchedulingUsable(AvailabilityState::Preferred));
    EXPECT_TRUE(isSchedulingUsable(AvailabilityState::Inconvenient));
    EXPECT_FALSE(isSchedulingUsable(AvailabilityState::Negotiable));
    EXPECT_FALSE(isSchedulingUsable(AvailabilityState::Unavailable));
    EXPECT_FALSE(isSchedulingUsable(AvailabilityState::Unknown));
    EXPECT_FALSE(isSchedulingUsable(AvailabilityState::Unconfirmed));

    EXPECT_TRUE(requiresApprovalToMove(AvailabilityState::Negotiable));
    EXPECT_FALSE(requiresApprovalToMove(AvailabilityState::Available));

    EXPECT_TRUE(combineAvailability(AvailabilityState::Unavailable, AvailabilityState::Preferred)
                == AvailabilityState::Unavailable);
    EXPECT_TRUE(combineAvailability(AvailabilityState::Preferred, AvailabilityState::Available)
                == AvailabilityState::Preferred);
    EXPECT_TRUE(combineAvailability(AvailabilityState::Unknown, AvailabilityState::Negotiable)
                == AvailabilityState::Negotiable);
    EXPECT_TRUE(combineAvailability(AvailabilityState::Unknown, AvailabilityState::Available)
                == AvailabilityState::Unknown);

    for (const auto state : {AvailabilityState::Available, AvailabilityState::Preferred,
                             AvailabilityState::Inconvenient, AvailabilityState::Negotiable,
                             AvailabilityState::Unavailable, AvailabilityState::Unknown,
                             AvailabilityState::Unconfirmed}) {
        EXPECT_TRUE(std::string(stateMeaning(state)).size() > 0);
    }
}

TEST(pasted_message_parses_text_with_ambiguity_markers)
{
    const LocalDate reference{2026, 3, 2};
    const LocalDate monday = reference.addDays(-(reference.isoWeekday() - 1));
    const auto parsed = parsePastedAvailability(
        "Monday: unavailable because of club / Tuesday: generally available after 17:30 / "
        "Wednesday: 16:30-17:30",
        reference);

    EXPECT_EQ(parsed.intervals.size(), 3u);
    if (parsed.intervals.size() != 3) {
        return;
    }

    EXPECT_EQ(parsed.intervals[0].date, monday);
    EXPECT_EQ(parsed.intervals[0].state, AvailabilityState::Unavailable);
    EXPECT_EQ(parsed.intervals[0].reason, std::string("club"));
    EXPECT_FALSE(parsed.intervals[0].end.has_value());
    EXPECT_NEAR(parsed.intervals[0].confidence, 1.0, 0.001);

    EXPECT_EQ(parsed.intervals[1].date, monday.addDays(1));
    EXPECT_EQ(parsed.intervals[1].state, AvailabilityState::Available);
    EXPECT_TRUE(parsed.intervals[1].begin.has_value());
    EXPECT_EQ(parsed.intervals[1].begin->hour, 17);
    EXPECT_EQ(parsed.intervals[1].begin->minute, 30);
    EXPECT_TRUE(std::find(parsed.intervals[1].ambiguityFlags.begin(),
                          parsed.intervals[1].ambiguityFlags.end(), "end-time-assumed")
                != parsed.intervals[1].ambiguityFlags.end());

    EXPECT_EQ(parsed.intervals[2].date, monday.addDays(2));
    EXPECT_TRUE(parsed.intervals[2].begin.has_value() && parsed.intervals[2].end.has_value());
    EXPECT_EQ(parsed.intervals[2].begin->hour, 16);
    EXPECT_EQ(parsed.intervals[2].begin->minute, 30);
    EXPECT_EQ(parsed.intervals[2].end->hour, 17);
    EXPECT_EQ(parsed.intervals[2].end->minute, 30);
    EXPECT_NEAR(parsed.intervals[2].confidence, 0.7, 0.001);

    const auto vague = parsePastedAvailability("Thursday: maybe sometime", reference);
    EXPECT_EQ(vague.intervals.size(), 1u);
    if (!vague.intervals.empty()) {
        EXPECT_EQ(vague.intervals[0].state, AvailabilityState::Negotiable);
        EXPECT_TRUE(std::find(vague.intervals[0].ambiguityFlags.begin(),
                              vague.intervals[0].ambiguityFlags.end(), "default-window-assumed")
                    != vague.intervals[0].ambiguityFlags.end());
        EXPECT_TRUE(vague.intervals[0].confidence < 1.0);
    }
}

TEST(availability_package_round_trip)
{
    AvailabilityPackage package;
    package.packageId = "package-1";
    package.requestId = "request-1";
    package.timeZoneId = "Europe/Berlin";
    package.participant = participantId("participant-1");
    package.participantDisplayName = "Ana";
    package.rangeBegin = LocalDate{2026, 3, 2};
    package.rangeEnd = LocalDate{2026, 3, 8};
    package.generatedAt = utc(2026, 3, 1, 12, 0);
    package.source = AvailabilitySource::OfflineForm;
    package.privacy = PrivacyRestriction::SharedWithGroup;
    package.shareable = true;
    package.confirmed = true;
    package.entries = {entry(span(2026, 3, 2, 16, 0, 90), AvailabilityState::Unavailable, "club"),
                       entry(span(2026, 3, 3, 17, 30, 120), AvailabilityState::Preferred, "after work")};

    const std::string text = serializeAvailabilityPackage(package);
    const auto parsed = parseAvailabilityPackage(text);
    EXPECT_TRUE(parsed.hasValue());
    if (!parsed.hasValue()) {
        return;
    }
    EXPECT_EQ(parsed.value().formatId, std::string("equilorien-availability"));
    EXPECT_EQ(parsed.value().schemaVersion, 1);
    EXPECT_EQ(parsed.value().timeZoneId, std::string("Europe/Berlin"));
    EXPECT_EQ(parsed.value().participant.value(), std::string("participant-1"));
    EXPECT_EQ(parsed.value().participantDisplayName, std::string("Ana"));
    const LocalDate expectedBegin{2026, 3, 2};
    EXPECT_EQ(parsed.value().rangeBegin, expectedBegin);
    EXPECT_EQ(parsed.value().generatedAt, utc(2026, 3, 1, 12, 0));
    EXPECT_EQ(parsed.value().entries.size(), 2u);
    if (parsed.value().entries.size() == 2) {
        EXPECT_EQ(parsed.value().entries[0].state, AvailabilityState::Unavailable);
        EXPECT_EQ(parsed.value().entries[0].note, std::string("club"));
        EXPECT_EQ(parsed.value().entries[1].interval.begin(), span(2026, 3, 3, 17, 30, 120).begin());
    }

    const auto wrongFormat = parseAvailabilityPackage("{\"format\":\"something-else\",\"schemaVersion\":1}");
    EXPECT_FALSE(wrongFormat.hasValue());
    EXPECT_EQ(wrongFormat.error().code, core::ErrorCode::Validation);

    const auto newerVersion = parseAvailabilityPackage("{\"format\":\"equilorien-availability\",\"schemaVersion\":99}");
    EXPECT_FALSE(newerVersion.hasValue());
    EXPECT_EQ(newerVersion.error().code, core::ErrorCode::Unsupported);
}

TEST(availability_package_rejects_out_of_range_timestamps)
{
    // A JSON number is a double: 1e300 cannot be represented as epoch seconds.
    // It must be a validation error, not an undefined cast.
    const auto hugeGeneratedAt = parseAvailabilityPackage(
        "{\"format\":\"equilorien-availability\",\"schemaVersion\":1,\"generatedAt\":1e300}");
    EXPECT_FALSE(hugeGeneratedAt.hasValue());
    EXPECT_EQ(hugeGeneratedAt.error().code, core::ErrorCode::Validation);

    const auto hugeEntry = parseAvailabilityPackage(
        "{\"format\":\"equilorien-availability\",\"schemaVersion\":1,"
        "\"entries\":[{\"begin\":0,\"end\":1e300,\"state\":\"unknown\"}]}");
    EXPECT_FALSE(hugeEntry.hasValue());
    EXPECT_EQ(hugeEntry.error().code, core::ErrorCode::Validation);
}

TEST(offline_form_is_self_contained)
{
    OfflineFormOptions options;
    options.title = "Availability <request>";
    options.requestId = "request-42";
    options.participantId = "participant-1";
    options.participantDisplayName = "Ana <Ana>";
    options.rangeBegin = LocalDate{2026, 3, 2};
    options.rangeEnd = LocalDate{2026, 3, 8};
    options.timeZoneId = "Europe/Berlin";

    const std::string html = generateOfflineAvailabilityForm(options);
    EXPECT_TRUE(html.find("equilorien-availability") != std::string::npos);
    EXPECT_TRUE(html.find("<script>") != std::string::npos);
    EXPECT_TRUE(html.find("request-42") != std::string::npos);
    EXPECT_TRUE(html.find("&lt;Ana&gt;") != std::string::npos);
    EXPECT_TRUE(html.find("type=\"date\"") != std::string::npos);

    std::string lower = html;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    EXPECT_TRUE(lower.find("http") == std::string::npos);
    EXPECT_TRUE(lower.find("src=") == std::string::npos);
    EXPECT_TRUE(lower.find("<link") == std::string::npos);
    EXPECT_TRUE(lower.find("@import") == std::string::npos);
    EXPECT_TRUE(lower.find("fetch(") == std::string::npos);
    EXPECT_TRUE(lower.find("xmlhttprequest") == std::string::npos);
    EXPECT_TRUE(lower.find("cdn") == std::string::npos);
}

TEST(table_import_reports_invalid_rows)
{
    std::vector<TableRow> rows{
        TableRow{{"date", "from", "to", "state", "note"}},
        TableRow{{"2026-03-02", "16:00", "18:00", "unavailable", "club"}},
        TableRow{{"2026-03-03", "", "", "nonsense", ""}},
        TableRow{{"not-a-date", "10:00", "11:00", "available", ""}},
    };
    TableImportOptions options;
    options.hasHeader = true;
    const auto result = importTableRows(rows, options, utcZone());
    EXPECT_EQ(result.entries.size(), 1u);
    EXPECT_EQ(result.errors.size(), 2u);
    if (!result.entries.empty()) {
        EXPECT_EQ(result.entries[0].state, AvailabilityState::Unavailable);
        EXPECT_EQ(result.entries[0].note, std::string("club"));
    }
}

TEST(external_busy_intervals_become_unavailable)
{
    StaticBusyIntervalSource source("ics-parser",
                                    {NormalizedBusyInterval{span(2026, 3, 2, 10, 0, 60), "lecture", "uid-1"}});
    const auto submissionValue =
        ingestBusyIntervals(participantId("participant-1"), "submission-1", source, span(2026, 3, 2, 8, 0, 600),
                            "UTC", utc(2026, 3, 1, 8, 0));
    EXPECT_EQ(submissionValue.source, AvailabilitySource::ExternalIcs);
    EXPECT_EQ(submissionValue.entries.size(), 1u);
    EXPECT_EQ(stateAt({submissionValue}, span(2026, 3, 2, 10, 0, 30), utcZone()), AvailabilityState::Unavailable);
}

TEST(unknown_and_unconfirmed_are_never_available)
{
    const auto id = participantId("participant-1");
    const auto unknown = submission("unknown-1", id,
                                    {entry(span(2026, 3, 2, 9, 0, 480), AvailabilityState::Unknown)});
    EXPECT_EQ(stateAt({unknown}, span(2026, 3, 2, 10, 0, 60), utcZone()), AvailabilityState::Unknown);
    EXPECT_FALSE(isSchedulingUsable(stateAt({unknown}, span(2026, 3, 2, 10, 0, 60), utcZone())));

    auto unconfirmed = submission("unconfirmed-1", id,
                                  {entry(span(2026, 3, 2, 9, 0, 480), AvailabilityState::Available)});
    unconfirmed.confirmed = false;
    EXPECT_EQ(stateAt({unconfirmed}, span(2026, 3, 2, 10, 0, 60), utcZone()), AvailabilityState::Unconfirmed);
    EXPECT_FALSE(isSchedulingUsable(stateAt({unconfirmed}, span(2026, 3, 2, 10, 0, 60), utcZone())));
}
