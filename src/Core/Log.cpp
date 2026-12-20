#include "Core/Log.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace equilorien::core {

namespace {

std::string normalizedKey(const std::string& key)
{
    std::string normalized;
    normalized.reserve(key.size());
    for (const char character : key) {
        if (std::isalnum(static_cast<unsigned char>(character)) != 0) {
            normalized.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(character))));
        }
    }
    return normalized;
}

// Keys that can carry private content. Matching is by prefix or containment of
// the normalized key, so "responsibilityTitle" and "attachmentPath" are both
// caught. Over-redacting a harmless field is preferable to leaking one.
const std::vector<std::string>& sensitiveTokens()
{
    static const std::vector<std::string> tokens{
        "title", "name",        "description", "summary", "notes",          "contact",    "email",
        "phone", "address",     "grade",       "score",   "points",         "attachment", "calendar",
        "event", "participant", "student",     "course",  "responsibility", "assessment", "location"};
    return tokens;
}

std::string formatField(const LogField& field)
{
    const std::string value = Log::redactedValue(field);
    if (value.find_first_of(" \t\"=") == std::string::npos) {
        return field.key + "=" + value;
    }
    return field.key + "=\"" + value + "\"";
}

std::string formatEntry(const LogEntry& entry)
{
    std::ostringstream stream;
    stream << '[' << std::setw(6) << std::setfill('0') << entry.sequence << "] " << toString(entry.level) << ' '
           << toString(entry.category) << ": " << entry.message;
    for (const LogField& field : entry.fields) {
        stream << ' ' << formatField(field);
    }
    return stream.str();
}

} // namespace

const char* toString(LogLevel level) noexcept
{
    switch (level) {
    case LogLevel::Debug: return "DEBUG";
    case LogLevel::Info: return "INFO";
    case LogLevel::Warning: return "WARN";
    case LogLevel::Error: return "ERROR";
    }
    return "INFO";
}

const char* toString(LogCategory category) noexcept
{
    switch (category) {
    case LogCategory::Application: return "application";
    case LogCategory::Database: return "database";
    case LogCategory::Migration: return "migration";
    case LogCategory::Solver: return "solver";
    case LogCategory::Import: return "import";
    case LogCategory::Performance: return "performance";
    case LogCategory::Privacy: return "privacy";
    case LogCategory::Ui: return "ui";
    }
    return "application";
}

Log& Log::instance()
{
    static Log logger;
    return logger;
}

void Log::setMinimumLevel(LogLevel level)
{
    std::lock_guard lock(mutex_);
    minimum_ = level;
}

LogLevel Log::minimumLevel() const
{
    std::lock_guard lock(mutex_);
    return minimum_;
}

void Log::addSink(std::unique_ptr<LogSink> sink)
{
    if (!sink) {
        return;
    }
    std::lock_guard lock(mutex_);
    sinks_.push_back(std::move(sink));
}

void Log::clearSinks()
{
    std::lock_guard lock(mutex_);
    sinks_.clear();
}

void Log::log(LogLevel level, LogCategory category, std::string message, std::vector<LogField> fields)
{
    std::lock_guard lock(mutex_);
    if (static_cast<int>(level) < static_cast<int>(minimum_)) {
        return;
    }
    LogEntry entry;
    entry.sequence = ++sequence_;
    entry.level = level;
    entry.category = category;
    entry.message = std::move(message);
    entry.fields = std::move(fields);
    for (LogField& field : entry.fields) {
        field.value = redactedValue(field);
    }

    if (bufferLimit_ > 0) {
        buffer_.push_back(entry);
        if (buffer_.size() > bufferLimit_) {
            buffer_.erase(buffer_.begin());
        }
    }
    for (const auto& sink : sinks_) {
        sink->write(entry);
    }
}

std::vector<LogEntry> Log::entries() const
{
    std::lock_guard lock(mutex_);
    return buffer_;
}

void Log::setBufferLimit(std::size_t limit)
{
    std::lock_guard lock(mutex_);
    bufferLimit_ = limit;
    if (buffer_.size() > bufferLimit_) {
        buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(buffer_.size() - bufferLimit_));
    }
}

std::string Log::diagnosticReport() const
{
    const std::vector<LogEntry> snapshot = entries();
    std::ostringstream stream;
    stream << "Equilorien diagnostic report\n";
    stream << "entries: " << snapshot.size() << "\n\n";
    for (const LogEntry& entry : snapshot) {
        stream << formatEntry(entry) << '\n';
    }
    return stream.str();
}

Status Log::exportDiagnostics(const std::string& path) const
{
    if (path.empty()) {
        return Status{makeError(ErrorCode::InvalidArgument, "no export path was given", "diagnostics")};
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) {
        return Status{makeError(ErrorCode::Io, "could not open the diagnostic export file", "diagnostics")};
    }
    file << diagnosticReport();
    if (!file) {
        return Status{makeError(ErrorCode::Io, "could not write the diagnostic export", "diagnostics")};
    }
    return {};
}

bool Log::isSensitiveKey(const std::string& key)
{
    const std::string normalized = normalizedKey(key);
    if (normalized.empty()) {
        return false;
    }
    for (const std::string& token : sensitiveTokens()) {
        if (normalized.rfind(token, 0) == 0 || normalized.find(token) != std::string::npos) {
            return true;
        }
    }
    return false;
}

std::string Log::redactedValue(const LogField& field)
{
    if (field.value.empty()) {
        return {};
    }
    return isSensitiveKey(field.key) ? std::string{"[redacted]"} : field.value;
}

} // namespace equilorien::core
