#pragma once

#include "Core/Result.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace equilorien::core {

enum class LogLevel {
    Debug,
    Info,
    Warning,
    Error
};

// Stable category identifiers. They are machine-readable, not user text.
enum class LogCategory {
    Application,
    Database,
    Migration,
    Solver,
    Import,
    Performance,
    Privacy,
    Ui
};

struct LogField {
    std::string key;
    std::string value;
};

struct LogEntry {
    std::int64_t sequence{0};
    LogLevel level{LogLevel::Info};
    LogCategory category{LogCategory::Application};
    std::string message;
    std::vector<LogField> fields;
};

[[nodiscard]] const char* toString(LogLevel level) noexcept;
[[nodiscard]] const char* toString(LogCategory category) noexcept;

class LogSink {
public:
    virtual ~LogSink() = default;
    virtual void write(const LogEntry& entry) = 0;
    virtual void flush() {}
};

// Process-wide, privacy-safe logger.
//
// The contract keeps private data out of logs by construction: `message` is a
// constant, non-identifying sentence, and every variable value goes into
// `fields`. Field keys that identify content (a responsibility title, calendar
// contents, contact data, grades, attachment paths) are redacted before an
// entry reaches a sink or the in-memory buffer.
class Log {
public:
    static Log& instance();

    void setMinimumLevel(LogLevel level);
    [[nodiscard]] LogLevel minimumLevel() const;
    void addSink(std::unique_ptr<LogSink> sink);
    void clearSinks();

    void log(LogLevel level, LogCategory category, std::string message, std::vector<LogField> fields = {});

    [[nodiscard]] std::vector<LogEntry> entries() const;
    // Number of entries kept in memory. Zero disables the in-memory buffer.
    void setBufferLimit(std::size_t limit);

    // Human-readable, already-redacted report that can be reviewed before it
    // is shared.
    [[nodiscard]] std::string diagnosticReport() const;
    [[nodiscard]] Status exportDiagnostics(const std::string& path) const;

    // True when the value of this field key must be redacted.
    [[nodiscard]] static bool isSensitiveKey(const std::string& key);
    // The value that may be written for `field` ("[redacted]" when sensitive).
    [[nodiscard]] static std::string redactedValue(const LogField& field);

private:
    Log() = default;

    mutable std::mutex mutex_;
    LogLevel minimum_{LogLevel::Info};
    std::size_t bufferLimit_{500};
    std::int64_t sequence_{0};
    std::vector<LogEntry> buffer_;
    std::vector<std::unique_ptr<LogSink>> sinks_;
};

} // namespace equilorien::core
