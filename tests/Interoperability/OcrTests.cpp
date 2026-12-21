#include "TestHarness.h"

#include "Interoperability/Json.h"
#include "Interoperability/Ocr.h"
#include "Interoperability/Timetable.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace equilorien::interoperability;
namespace core = equilorien::core;

namespace {

OcrLine line(std::string text, double x, double y, double width = 100.0, double height = 20.0,
             std::optional<double> confidence = std::nullopt)
{
    return OcrLine{std::move(text), BoundingBox{x, y, width, height}, confidence};
}

class SyntheticOcrEngine final : public OcrEngine {
public:
    SyntheticOcrEngine(std::string name, std::vector<OcrLine> lines)
        : name_(std::move(name)), lines_(std::move(lines))
    {
    }

    [[nodiscard]] std::string name() const override { return name_; }
    [[nodiscard]] bool isAvailable() const override { return true; }
    [[nodiscard]] core::Result<OcrResult> recognize(std::string_view) const override
    {
        return OcrResult{name_, lines_};
    }

private:
    std::string name_;
    std::vector<OcrLine> lines_;
};

std::vector<OcrLine> clearTimetable()
{
    return {
        line("Monday", 0, 0),
        line("Tuesday", 100, 0),
        line("08:00", 0, 30),
        line("09:30", 0, 60),
        line("Monday 08:00-09:30 Math", 0, 30),
        line("Tuesday 10:00-11:00 Physics", 100, 60),
    };
}

} // namespace

TEST(ocrUnavailableIsReportedHonestly)
{
    NullOcrEngine engine;
    EXPECT_FALSE(engine.isAvailable());
    EXPECT_EQ(engine.name(), std::string("none"));

    const auto result = engine.recognize("local-photo.png");
    EXPECT_FALSE(result.hasValue());
    if (!result.hasValue()) {
        EXPECT_EQ(result.error().code, core::ErrorCode::Unsupported);
    }

    const auto preview = ingestTimetableImage(engine, "local-photo.png", "local screenshot");
    EXPECT_FALSE(preview.hasValue());
    if (!preview.hasValue()) {
        EXPECT_EQ(preview.error().code, core::ErrorCode::Unsupported);
    }
}

TEST(ocrProcessAdapterIsOptionalAndLocal)
{
    LocalProcessOcrEngine unconfigured(LocalProcessOcrConfig{}, {});
    EXPECT_FALSE(unconfigured.isAvailable());
    EXPECT_FALSE(unconfigured.recognize("local-photo.png").hasValue());

    std::vector<std::string> captured;
    LocalProcessOcrConfig config;
    config.engineName = "tesseract";
    config.executable = "tesseract";
    config.arguments = {"{image}", "stdout"};
    LocalProcessOcrEngine engine(
        config,
        [&captured](const std::string& executable, const std::vector<std::string>& arguments)
            -> core::Result<std::string> {
            EXPECT_EQ(executable, std::string("tesseract"));
            captured = arguments;
            return std::string("Monday 08:00-09:30 Math\n\nTuesday 10:00-11:00 Physics");
        });

    EXPECT_TRUE(engine.isAvailable());
    const auto result = engine.recognize("local/photo.png");
    EXPECT_TRUE(result.hasValue());
    if (result.hasValue()) {
        EXPECT_EQ(result.value().engineName, std::string("tesseract"));
        EXPECT_EQ(result.value().lines.size(), std::size_t{2});
        EXPECT_EQ(result.value().lines[0].text, std::string("Monday 08:00-09:30 Math"));
        // Plain-text output has no confidence; it stays unknown.
        EXPECT_FALSE(result.value().lines[0].confidence.has_value());
    }
    EXPECT_EQ(captured.size(), std::size_t{2});
    EXPECT_EQ(captured[0], std::string("local/photo.png"));
    EXPECT_EQ(captured[1], std::string("stdout"));
}

TEST(localProcessOcrRefusesRemoteLocations)
{
    bool called = false;
    LocalProcessOcrEngine engine(LocalProcessOcrConfig{"local", "fake-ocr", {"{image}"}},
                                 [&called](const std::string&, const std::vector<std::string>&) {
                                     called = true;
                                     return core::Result<std::string>(std::string("text"));
                                 });
    const auto remote = engine.recognize("https://example.com/timetable.png");
    EXPECT_FALSE(remote.hasValue());
    if (!remote.hasValue()) {
        EXPECT_EQ(remote.error().code, core::ErrorCode::InvalidArgument);
    }
    // The configured runner is never asked to touch a remote location.
    EXPECT_FALSE(called);
}

TEST(ocrEngineSelectionDefaultsToLocalProcess)
{
    OcrEngineSelection selection;
    selection.localProcess.engineName = "local";
    selection.localProcess.executable = "fake-ocr";
    selection.runner = [](const std::string&, const std::vector<std::string>&) {
        return core::Result<std::string>(std::string("text"));
    };
    int adapterCalls = 0;
    selection.platformAdapter = [&adapterCalls]() -> std::unique_ptr<OcrEngine> {
        ++adapterCalls;
        return std::make_unique<SyntheticOcrEngine>("platform", std::vector<OcrLine>{});
    };

    const auto engine = makeOcrEngine(std::move(selection));
    EXPECT_TRUE(engine != nullptr);
    EXPECT_EQ(engine->name(), std::string("local"));
    // The platform adapter is optional and was not consulted.
    EXPECT_EQ(adapterCalls, 0);
}

TEST(ocrEngineSelectionFallsBackToThePlatformAdapter)
{
    OcrEngineSelection selection;
    int adapterCalls = 0;
    selection.platformAdapter = [&adapterCalls]() -> std::unique_ptr<OcrEngine> {
        ++adapterCalls;
        return std::make_unique<SyntheticOcrEngine>("platform", std::vector<OcrLine>{});
    };

    const auto engine = makeOcrEngine(std::move(selection));
    EXPECT_EQ(engine->name(), std::string("platform"));
    EXPECT_EQ(adapterCalls, 1);
}

TEST(ocrEngineSelectionPrefersPlatformOnlyWhenRequested)
{
    OcrEngineSelection selection;
    selection.localProcess.engineName = "local";
    selection.localProcess.executable = "fake-ocr";
    selection.runner = [](const std::string&, const std::vector<std::string>&) {
        return core::Result<std::string>(std::string("text"));
    };
    selection.platformAdapter = []() -> std::unique_ptr<OcrEngine> {
        return std::make_unique<SyntheticOcrEngine>("platform", std::vector<OcrLine>{});
    };
    selection.preferPlatformAdapter = true;

    EXPECT_EQ(makeOcrEngine(std::move(selection))->name(), std::string("platform"));
}

TEST(ocrEngineSelectionWithoutAnEngineIsHonest)
{
    const auto engine = makeOcrEngine(OcrEngineSelection{});
    EXPECT_EQ(engine->name(), std::string("none"));
    EXPECT_FALSE(engine->isAvailable());
}

TEST(imagePreprocessingStaysInTheCore)
{
    ImageBuffer rgba;
    rgba.width = 2;
    rgba.height = 1;
    rgba.channels = 4;
    rgba.pixels = {255, 0, 0, 255, 0, 255, 0, 255};

    BasicImagePreprocessor preprocessor;
    const auto gray = preprocessor.toGrayscale(rgba);
    EXPECT_TRUE(gray.hasValue());
    if (!gray.hasValue()) {
        return;
    }
    EXPECT_EQ(gray.value().channels, 1);
    EXPECT_EQ(gray.value().pixels.size(), std::size_t{2});

    const auto binary = preprocessor.threshold(gray.value(), 128);
    EXPECT_TRUE(binary.hasValue());
    if (binary.hasValue()) {
        EXPECT_EQ(binary.value().pixels[0], std::uint8_t{0});
        EXPECT_EQ(binary.value().pixels[1], std::uint8_t{255});
    }

    const auto scaled = preprocessor.scale(rgba, 2.0);
    EXPECT_TRUE(scaled.hasValue());
    if (scaled.hasValue()) {
        EXPECT_EQ(scaled.value().width, 4);
        EXPECT_EQ(scaled.value().height, 2);
        EXPECT_EQ(scaled.value().pixels.size(), std::size_t{32});
    }

    EXPECT_FALSE(preprocessor.scale(rgba, 0.0).hasValue());
    ImageBuffer broken;
    broken.width = 1;
    broken.height = 1;
    broken.channels = 2;
    broken.pixels = {0, 0};
    EXPECT_FALSE(preprocessor.toGrayscale(broken).hasValue());
    EXPECT_FALSE(preprocessor.threshold(rgba, 128).hasValue());
}

TEST(timetableDetectionWithClearBlock)
{
    const std::vector<OcrLine> lines = clearTimetable();
    const TimetableLayout layout = detectTimetableLayout(lines);
    EXPECT_EQ(layout.dayColumns.size(), std::size_t{2});
    EXPECT_EQ(layout.timeRows.size(), std::size_t{2});
    EXPECT_TRUE(layout.complete());
    EXPECT_FALSE(layout.requiresUserAssistance);

    const TimetableDetection detection = recognizeTimetable(lines, layout);
    EXPECT_EQ(detection.candidates.size(), std::size_t{2});
    EXPECT_FALSE(detection.requiresUserAssistance);
    if (detection.candidates.size() != 2) {
        return;
    }

    const TimetableCandidate& first = detection.candidates[0];
    EXPECT_EQ(first.weekday.value_or(0), 1);
    EXPECT_TRUE(first.start.has_value() && first.end.has_value());
    if (first.start && first.end) {
        EXPECT_EQ(first.start->hour, 8);
        EXPECT_EQ(first.start->minute, 0);
        EXPECT_EQ(first.end->hour, 9);
        EXPECT_EQ(first.end->minute, 30);
    }
    EXPECT_EQ(first.title, std::string("Math"));
    EXPECT_TRUE(first.ambiguityFlags.empty());
    EXPECT_EQ(first.state, CandidateState::Proposed);

    const TimetableCandidate& second = detection.candidates[1];
    EXPECT_EQ(second.weekday.value_or(0), 2);
    EXPECT_EQ(second.title, std::string("Physics"));
    EXPECT_TRUE(second.start.has_value() && second.end.has_value());
}

TEST(ambiguousTimeYieldsMarkersInsteadOfAGuess)
{
    const std::vector<OcrLine> lines = {
        line("Monday 16:30", 0, 0),
        line("Monday 08:00 10:00 12:00", 0, 30),
    };
    const TimetableDetection detection = recognizeTimetable(lines);
    EXPECT_TRUE(detection.requiresUserAssistance);
    EXPECT_EQ(detection.candidates.size(), std::size_t{4});
    if (detection.candidates.size() != 4) {
        return;
    }

    EXPECT_EQ(detection.candidates[0].weekday.value_or(0), 1);
    EXPECT_TRUE(detection.candidates[0].start.has_value());
    // A single clock is not turned into a range.
    EXPECT_FALSE(detection.candidates[0].end.has_value());
    EXPECT_TRUE(std::find(detection.candidates[0].ambiguityFlags.begin(),
                          detection.candidates[0].ambiguityFlags.end(), "single-time")
                != detection.candidates[0].ambiguityFlags.end());
    EXPECT_TRUE(std::find(detection.candidates[0].ambiguityFlags.begin(),
                          detection.candidates[0].ambiguityFlags.end(), "end-unknown")
                != detection.candidates[0].ambiguityFlags.end());

    for (std::size_t i = 1; i < detection.candidates.size(); ++i) {
        EXPECT_FALSE(detection.candidates[i].end.has_value());
        EXPECT_TRUE(std::find(detection.candidates[i].ambiguityFlags.begin(),
                              detection.candidates[i].ambiguityFlags.end(), "multiple-times")
                    != detection.candidates[i].ambiguityFlags.end());
    }
}

TEST(unresolvedDayColumnRequiresUserAssistance)
{
    const TimetableDetection detection = recognizeTimetable({line("08:00-09:30 Math", 0, 0)});
    EXPECT_TRUE(detection.requiresUserAssistance);
    EXPECT_EQ(detection.candidates.size(), std::size_t{1});
    if (detection.candidates.size() != 1) {
        return;
    }
    EXPECT_FALSE(detection.candidates[0].weekday.has_value());
    EXPECT_TRUE(std::find(detection.candidates[0].ambiguityFlags.begin(),
                          detection.candidates[0].ambiguityFlags.end(), "weekday-unresolved")
                != detection.candidates[0].ambiguityFlags.end());

    const TimetableLayout layout = detectTimetableLayout({line("Monday", 0, 0), line("Tuesday", 50, 0)});
    EXPECT_TRUE(layout.requiresUserAssistance);
    EXPECT_FALSE(layout.notes.empty());
    EXPECT_FALSE(layout.weekdayAt(75.0).has_value());

    const TimetableLayout multi = detectTimetableLayout({line("Monday Tuesday", 0, 0)});
    EXPECT_TRUE(multi.requiresUserAssistance);
    EXPECT_TRUE(multi.dayColumns.empty());
}

TEST(reviewTransitionsGateAuthoritativeEntries)
{
    const TimetableDetection detection = recognizeTimetable(clearTimetable());
    EXPECT_EQ(detection.candidates.size(), std::size_t{2});
    if (detection.candidates.size() != 2) {
        return;
    }
    TimetableReview review(detection.candidates);
    EXPECT_EQ(review.authoritative().size(), std::size_t{0});
    EXPECT_EQ(review.proposed().size(), std::size_t{2});

    EXPECT_TRUE(review.confirm(0).ok());
    EXPECT_EQ(review.authoritative().size(), std::size_t{1});
    EXPECT_EQ(review.proposed().size(), std::size_t{1});

    TimetableCandidate edit = review.candidates()[0];
    edit.end = core::LocalTime{10, 0, 0};
    EXPECT_TRUE(review.edit(0, edit).ok());
    EXPECT_EQ(review.candidates()[0].state, CandidateState::Proposed);
    EXPECT_EQ(review.authoritative().size(), std::size_t{0});

    EXPECT_TRUE(review.reject(1).ok());
    EXPECT_EQ(review.candidates()[1].state, CandidateState::Rejected);
    EXPECT_FALSE(review.confirm(1).ok());
    EXPECT_TRUE(review.edit(1, edit).ok());
    EXPECT_EQ(review.candidates()[1].state, CandidateState::Proposed);
    EXPECT_FALSE(review.confirm(9).ok());
}

TEST(incompleteCandidateCannotBeConfirmed)
{
    TimetableCandidate candidate;
    candidate.id = "c1";
    candidate.weekday = 1;
    candidate.start = core::LocalTime{16, 30, 0};
    TimetableReview review({candidate});
    const core::Status status = review.confirm(0);
    EXPECT_FALSE(status.ok());
    if (!status.ok()) {
        EXPECT_EQ(status.error().code, core::ErrorCode::Validation);
    }
    EXPECT_EQ(review.authoritative().size(), std::size_t{0});
    EXPECT_EQ(review.candidates()[0].state, CandidateState::Proposed);
}

TEST(timetablePreviewJsonRoundTrips)
{
    TimetablePreview preview;
    preview.sourceDescription = "local screenshot";
    preview.engineName = "synthetic";
    preview.lines = {line("Monday", 0, 0, 100, 20, 0.9), line("08:00-09:30 Math", 0, 30)};

    TimetableCandidate candidate;
    candidate.id = "c1";
    candidate.weekday = 1;
    candidate.start = core::LocalTime{8, 0, 0};
    candidate.end = core::LocalTime{9, 30, 0};
    candidate.title = "Math";
    candidate.sourceLine = "08:00-09:30 Math";
    candidate.confidence = 0.8;
    candidate.ambiguityFlags = {"weekday-from-column", "end-unknown"};
    candidate.state = CandidateState::Confirmed;
    preview.candidates.push_back(candidate);
    preview.notes = {"column resolved"};
    preview.requiresUserAssistance = false;

    const std::string text = serializeJson(preview.toJson());
    const auto parsed = parseJson(text);
    EXPECT_TRUE(parsed.hasValue());
    if (!parsed.hasValue()) {
        return;
    }
    const auto restored = TimetablePreview::fromJson(parsed.value());
    EXPECT_TRUE(restored.hasValue());
    if (!restored.hasValue()) {
        return;
    }
    EXPECT_EQ(restored.value(), preview);

    EXPECT_FALSE(TimetablePreview::fromJson(JsonValue("not an object")).hasValue());
}

TEST(timetablePreviewHasNoExternalReferences)
{
    TimetablePreview preview;
    preview.sourceDescription = "local screenshot";
    preview.engineName = "tesseract";
    preview.lines = {line("Monday 08:00-09:30 Math", 0, 0)};
    const std::string text = serializeJson(preview.toJson());
    EXPECT_TRUE(text.find("http://") == std::string::npos);
    EXPECT_TRUE(text.find("https://") == std::string::npos);
    EXPECT_TRUE(text.find("base64") == std::string::npos);
    EXPECT_TRUE(text.find("imageData") == std::string::npos);
}

TEST(timetablePipelineProducesProposedCandidates)
{
    SyntheticOcrEngine engine("synthetic", clearTimetable());
    const auto preview = ingestTimetableImage(engine, "local.png", "local screenshot");
    EXPECT_TRUE(preview.hasValue());
    if (!preview.hasValue()) {
        return;
    }
    EXPECT_EQ(preview.value().sourceDescription, std::string("local screenshot"));
    EXPECT_EQ(preview.value().engineName, std::string("synthetic"));
    EXPECT_EQ(preview.value().candidates.size(), std::size_t{2});
    for (const TimetableCandidate& candidate : preview.value().candidates) {
        EXPECT_EQ(candidate.state, CandidateState::Proposed);
    }
}

TEST(localProcessOcrEngineComposesTheConfiguredArguments)
{
    std::string seenExecutable;
    std::vector<std::string> seenArguments;
    LocalProcessOcrConfig config;
    config.engineName = "external";
    config.executable = "fake-ocr";
    config.arguments = {"--image", "{image}", "stdout"};
    LocalProcessOcrEngine engine(config, [&](const std::string& executable,
                                            const std::vector<std::string>& arguments) {
        seenExecutable = executable;
        seenArguments = arguments;
        return core::Result<std::string>(std::string("Monday 08:00-09:30 Math"));
    });
    EXPECT_TRUE(engine.isAvailable());
    EXPECT_EQ(engine.name(), std::string("external"));
    const auto recognized = engine.recognize("local.png");
    EXPECT_TRUE(recognized.hasValue());
    EXPECT_EQ(seenExecutable, std::string("fake-ocr"));
    EXPECT_EQ(seenArguments.size(), std::size_t{3});
    EXPECT_EQ(seenArguments[1], std::string("local.png"));
    EXPECT_EQ(recognized.value().lines.front().text, std::string("Monday 08:00-09:30 Math"));

    // Without an argument containing {image} the path is appended last.
    config.arguments = {"stdout"};
    LocalProcessOcrEngine appending(config, [&](const std::string&,
                                                const std::vector<std::string>& arguments) {
        seenArguments = arguments;
        return core::Result<std::string>(std::string("text"));
    });
    EXPECT_TRUE(appending.recognize("second.png").hasValue());
    EXPECT_EQ(seenArguments.back(), std::string("second.png"));

    // A missing executable or runner is reported, never assumed available.
    LocalProcessOcrEngine unconfigured(LocalProcessOcrConfig{}, OcrProcessRunner{});
    EXPECT_FALSE(unconfigured.isAvailable());
    EXPECT_FALSE(unconfigured.recognize("local.png").hasValue());

    LocalProcessOcrEngine failing(config, [](const std::string&, const std::vector<std::string>&) {
        return core::Result<std::string>(
            core::makeError(core::ErrorCode::NotFound, "the OCR binary is not installed"));
    });
    EXPECT_FALSE(failing.recognize("local.png").hasValue());
}
