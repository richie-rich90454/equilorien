#pragma once

#include "Core/Log.h"

#include <cstddef>
#include <fstream>
#include <mutex>
#include <string>

namespace equilorien::platform {

// Appends one line per entry to a log file and rotates it when it grows past
// `maxBytes`, keeping at most `keepFiles` older files. The sink never creates
// parent directories implicitly and never throws: an unwritable file simply
// stops recording.
class RotatingFileSink final : public core::LogSink {
public:
    RotatingFileSink(std::string path, std::size_t maxBytes = 1024 * 1024, int keepFiles = 3);
    ~RotatingFileSink() override;

    RotatingFileSink(const RotatingFileSink&) = delete;
    RotatingFileSink& operator=(const RotatingFileSink&) = delete;

    void write(const core::LogEntry& entry) override;
    void flush() override;

    [[nodiscard]] const std::string& path() const noexcept { return path_; }
    [[nodiscard]] bool isOpen() const { return file_.is_open(); }

private:
    void rotate();

    std::string path_;
    std::size_t maxBytes_;
    int keepFiles_;
    std::size_t written_{0};
    std::ofstream file_;
    mutable std::mutex mutex_;
};

// Directory beside the user's data where logs are written. Empty when no
// writable location is known.
[[nodiscard]] std::string defaultLogDirectory();
[[nodiscard]] std::string defaultLogFilePath();

} // namespace equilorien::platform
