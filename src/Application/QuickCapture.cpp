#include "Application/QuickCapture.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace equilorien::application {

namespace {

std::string lowered(const std::string& text)
{
    std::string result = text;
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return result;
}

std::string stripTrailingPunctuation(const std::string& token)
{
    std::size_t end = token.size();
    while (end > 0 &&
           (token[end - 1] == ',' || token[end - 1] == '.' || token[end - 1] == ';' ||
            (token[end - 1] == ':' && end > 1 && !std::isdigit(static_cast<unsigned char>(token[end - 2]))))) {
        --end;
    }
    return token.substr(0, end);
}

bool parseNumber(const std::string& text, double& value)
{
    if (text.empty()) {
        return false;
    }
    char* end = nullptr;
    value = std::strtod(text.c_str(), &end);
    return end != nullptr && *end == '\0';
}

std::optional<core::LocalTime> parseTimeToken(const std::string& token)
{
    const std::string text = lowered(stripTrailingPunctuation(token));
    int hour = -1;
    int minute = 0;

    const auto colon = text.find(':');
    if (colon != std::string::npos) {
        const std::string hourPart = text.substr(0, colon);
        std::string minutePart = text.substr(colon + 1);
        bool pm = false;
        bool am = false;
        if (!minutePart.empty() && (minutePart.back() == 'p' || minutePart.back() == 'a')) {
            pm = minutePart.back() == 'p';
            am = minutePart.back() == 'a';
            minutePart.pop_back();
            if (!minutePart.empty() && minutePart.back() == 'm') {
                minutePart.pop_back();
            }
        }
        double h = 0;
        double m = 0;
        if (!parseNumber(hourPart, h) || !parseNumber(minutePart, m)) {
            return std::nullopt;
        }
        hour = static_cast<int>(h);
        minute = static_cast<int>(m);
        if (pm && hour < 12) {
            hour += 12;
        }
        if (am && hour == 12) {
            hour = 0;
        }
    } else {
        std::string numeric = text;
        bool pm = false;
        bool am = false;
        if (numeric.size() >= 2 && numeric.back() == 'm' &&
            (numeric[numeric.size() - 2] == 'p' || numeric[numeric.size() - 2] == 'a')) {
            pm = numeric[numeric.size() - 2] == 'p';
            am = numeric[numeric.size() - 2] == 'a';
            numeric.resize(numeric.size() - 2);
        } else if (!numeric.empty() && (numeric.back() == 'p' || numeric.back() == 'a')) {
            pm = numeric.back() == 'p';
            am = numeric.back() == 'a';
            numeric.pop_back();
        } else {
            return std::nullopt;
        }
        double h = 0;
        if (!parseNumber(numeric, h)) {
            return std::nullopt;
        }
        hour = static_cast<int>(h);
        if (pm && hour < 12) {
            hour += 12;
        }
        if (am && hour == 12) {
            hour = 0;
        }
    }

    if (hour < 0 || hour > 23 || minute < 0 || minute > 59) {
        return std::nullopt;
    }
    return core::LocalTime{hour, minute, 0};
}

std::optional<core::Duration> parseDurationText(const std::string& numberText, const std::string& unitText)
{
    double number = 0;
    if (!parseNumber(numberText, number)) {
        return std::nullopt;
    }
    const std::string unit = lowered(unitText);
    double minutes = 0;
    if (unit == "min" || unit == "mins" || unit == "minute" || unit == "minutes") {
        minutes = number;
    } else if (unit == "h" || unit == "hr" || unit == "hrs" || unit == "hour" || unit == "hours") {
        minutes = number * 60.0;
    } else {
        return std::nullopt;
    }
    if (minutes <= 0.0 || minutes > 24.0 * 60.0) {
        return std::nullopt;
    }
    return core::Duration::fromMinutes(minutes);
}

// A token such as "90min" or "1.5h" carries its own unit.
std::optional<core::Duration> parseCombinedDuration(const std::string& token)
{
    const std::string text = lowered(stripTrailingPunctuation(token));
    static const std::array<const char*, 6> kUnits{"minutes", "minute", "mins", "min", "hours", "hour"};
    for (const char* unit : kUnits) {
        const std::string suffix = unit;
        if (text.size() > suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0) {
            return parseDurationText(text.substr(0, text.size() - suffix.size()), suffix);
        }
    }
    if (!text.empty() && (text.back() == 'h')) {
        return parseDurationText(text.substr(0, text.size() - 1), "h");
    }
    return std::nullopt;
}

std::optional<core::LocalDate> parseWeekday(const std::string& token, core::LocalDate today)
{
    static const std::array<const char*, 7> kWeekdays{"monday", "tuesday",  "wednesday", "thursday",
                                                      "friday", "saturday", "sunday"};
    static const std::array<const char*, 7> kShort{"mon", "tue", "wed", "thu", "fri", "sat", "sun"};
    const std::string text = lowered(stripTrailingPunctuation(token));
    for (int index = 0; index < 7; ++index) {
        if (text == kWeekdays[static_cast<std::size_t>(index)] || text == kShort[static_cast<std::size_t>(index)]) {
            const int target = index + 1;
            const int delta = (target - today.isoWeekday() + 7) % 7;
            return today.addDays(delta);
        }
    }
    return std::nullopt;
}

bool isFiller(const std::string& token)
{
    static const std::array<const char*, 8> kFillers{"approximately", "about",    "roughly", "for", "at", "on",
                                                     "due",           "remaining"};
    const std::string text = lowered(stripTrailingPunctuation(token));
    return std::find_if(kFillers.begin(), kFillers.end(), [&](const char* filler) { return text == filler; }) !=
           kFillers.end();
}

std::string trim(const std::string& text)
{
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) {
        ++begin;
    }
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) {
        --end;
    }
    std::string result = text.substr(begin, end - begin);
    while (!result.empty() && (result.back() == ',' || result.back() == ';')) {
        result.pop_back();
    }
    return result;
}

const std::map<std::string, std::string>& typeHints()
{
    static const std::map<std::string, std::string> kHints{
        {"major", "major-assessment"},
        {"minor", "minor-assessment"},
        {"exam", "examination"},
        {"examination", "examination"},
        {"quiz", "quiz"},
        {"essay", "essay"},
        {"homework", "homework"},
        {"meeting", "meeting"},
        {"tutoring", "tutoring"},
        {"appointment", "appointment"},
        {"registration", "registration"},
        {"lab", "laboratory-report"},
        {"presentation", "presentation"},
        {"reading", "reading"},
    };
    return kHints;
}

} // namespace

CapturedDraft parseQuickCapture(const std::string& text, core::LocalDate today)
{
    CapturedDraft draft;
    std::vector<std::string> tokens;
    {
        std::string current;
        for (char c : text) {
            if (std::isspace(static_cast<unsigned char>(c))) {
                if (!current.empty()) {
                    tokens.push_back(current);
                    current.clear();
                }
            } else {
                current.push_back(c);
            }
        }
        if (!current.empty()) {
            tokens.push_back(current);
        }
    }

    std::vector<bool> consumed(tokens.size(), false);
    std::optional<core::LocalDate> pendingDate;

    for (std::size_t i = 0; i < tokens.size(); ++i) {
        if (consumed[i]) {
            continue;
        }
        const std::string token = lowered(stripTrailingPunctuation(tokens[i]));

        // "due <date>" marks a deadline, not a working date.
        if (token == "due") {
            for (std::size_t j = i + 1; j < tokens.size() && j <= i + 2; ++j) {
                if (isFiller(tokens[j])) {
                    continue;
                }
                std::optional<core::LocalDate> date = parseWeekday(tokens[j], today);
                if (!date) {
                    const auto iso = core::LocalDate::parseIso(stripTrailingPunctuation(tokens[j]));
                    date = iso;
                }
                if (date) {
                    draft.deadline = date;
                    consumed[i] = true;
                    consumed[j] = true;
                    break;
                }
            }
            continue;
        }

        if (const auto weekday = parseWeekday(tokens[i], today)) {
            pendingDate = weekday;
            consumed[i] = true;
            continue;
        }
        if (token == "tomorrow") {
            pendingDate = today.addDays(1);
            consumed[i] = true;
            continue;
        }
        if (token == "today") {
            pendingDate = today;
            consumed[i] = true;
            continue;
        }
        if (const auto iso = core::LocalDate::parseIso(stripTrailingPunctuation(tokens[i]))) {
            pendingDate = iso;
            consumed[i] = true;
            continue;
        }

        if (const auto time = parseTimeToken(tokens[i])) {
            draft.time = time;
            consumed[i] = true;
            continue;
        }

        if (const auto combined = parseCombinedDuration(tokens[i])) {
            draft.duration = combined;
            consumed[i] = true;
            continue;
        }
        {
            double number = 0;
            if (parseNumber(stripTrailingPunctuation(tokens[i]), number) && i + 1 < tokens.size()) {
                if (const auto duration = parseDurationText(stripTrailingPunctuation(tokens[i]),
                                                            stripTrailingPunctuation(tokens[i + 1]))) {
                    draft.duration = duration;
                    consumed[i] = true;
                    consumed[i + 1] = true;
                    continue;
                }
            }
        }

        const auto hint = typeHints().find(token);
        if (hint != typeHints().end() && !draft.typeHint) {
            // Classification adjectives ("major", "minor") modify a title.
            // Noun hints ("essay", "meeting") only count as hints when they are
            // not the whole title, so "Tutoring Wednesday" keeps "Tutoring".
            const bool adjective = token == "major" || token == "minor";
            if (adjective || i > 0) {
                draft.typeHint = hint->second;
                consumed[i] = true;
                continue;
            }
            draft.typeHint = hint->second;
        }
    }

    if (pendingDate) {
        draft.date = pendingDate;
    }

    // Remove filler words only when they are adjacent to a recognized element
    // ("approximately 90 min", "2 hours remaining"), never from an unrelated
    // title such as "About page redesign".
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        if (consumed[i] || !isFiller(tokens[i])) {
            continue;
        }
        const bool nextIsValue = i + 1 < tokens.size() && consumed[i + 1];
        const bool previousIsValue = i > 0 && consumed[i - 1];
        if (nextIsValue || previousIsValue) {
            consumed[i] = true;
        }
    }

    std::string title;
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        if (!consumed[i]) {
            if (!title.empty()) {
                title.push_back(' ');
            }
            title += tokens[i];
        }
    }
    title = trim(title);
    if (title.empty()) {
        title = "Untitled";
    }
    draft.title = title;
    return draft;
}

} // namespace equilorien::application
