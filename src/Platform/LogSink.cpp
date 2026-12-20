#include "Platform/LogSink.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <sstream>

namespace equilorien::platform {

namespace {

std::string timestamp()
{
    const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    std::ostringstream stream;
    stream << std::put_time(&local, "%Y-%m-%d %H:%M:%S");
    return stream.str();
}

std::string fieldText(const core::LogField& field)
{
    if (field.value.find_first_of(" \t\"=") == std::string::npos) {
        return field.key + "=" + field.value;
    }
    return field.key + "=\"" + field.value + "\"";
}

} // namespace

RotatingFileSink::RotatingFileSink(std::string path, std::size_t maxBytes, int keepFiles)
    : path_(std::move(path)), maxBytes_(std::max<std::size_t>(1024, maxBytes)), keepFiles_(std::max(0, keepFiles))
{
    if (path_.empty()) {
        return;
    }
    std::error_code error;
    const std::filesystem::path parent = std::filesystem::path(path_).parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, error);
    }
    file_.open(path_, std::ios::binary | std::ios::app);
    if (file_) {
        const auto size = std::filesystem::file_size(path_, error);
        written_ = error ? 0 : static_cast<std::size_t>(size);
    }
}

RotatingFileSink::~RotatingFileSink()
{
    std::lock_guard lock(mutex_);
    if (file_.is_open()) {
        file_.flush();
        file_.close();
    }
}

void RotatingFileSink::write(const core::LogEntry& entry)
{
    std::lock_guard lock(mutex_);
    if (!file_.is_open()) {
        return;
    }
    std::ostringstream line;
    line << timestamp() << " [" << core::toString(entry.level) << "] " << core::toString(entry.category) << ": "
         << entry.message;
    for (const core::LogField& field : entry.fields) {
        line << ' ' << fieldText(field);
    }
    line << '\n';
    const std::string text = line.str();

    if (written_ + text.size() > maxBytes_) {
        rotate();
    }
    if (!file_.is_open()) {
        return;
    }
    file_.write(text.data(), static_cast<std::streamsize>(text.size()));
    written_ += text.size();
}

void RotatingFileSink::flush()
{
    std::lock_guard lock(mutex_);
    if (file_.is_open()) {
        file_.flush();
    }
}

void RotatingFileSink::rotate()
{
    file_.close();
    std::error_code error;
    if (keepFiles_ <= 0) {
        std::filesystem::remove(path_, error);
    } else {
        std::filesystem::remove(path_ + "." + std::to_string(keepFiles_), error);
        for (int index = keepFiles_ - 1; index >= 1; --index) {
            std::filesystem::rename(
                path_ + "." + std::to_string(index), path_ + "." + std::to_string(index + 1), error);
            error.clear();
        }
        std::filesystem::rename(path_, path_ + ".1", error);
    }
    file_.open(path_, std::ios::binary | std::ios::trunc);
    written_ = 0;
}

std::string defaultLogDirectory()
{
#ifdef _WIN32
    if (const char* local = std::getenv("LOCALAPPDATA"); local != nullptr && *local != '\0') {
        return std::string(local) + "\\Equilorien\\logs";
    }
#else
    if (const char* state = std::getenv("XDG_STATE_HOME"); state != nullptr && *state != '\0') {
        return std::string(state) + "/equilorien/logs";
    }
    if (const char* home = std::getenv("HOME"); home != nullptr && *home != '\0') {
        return std::string(home) + "/.local/state/equilorien/logs";
    }
#endif
    return {};
}

std::string defaultLogFilePath()
{
    const std::string directory = defaultLogDirectory();
    return directory.empty() ? std::string{} : directory + "/equilorien.log";
}

} // namespace equilorien::platform
