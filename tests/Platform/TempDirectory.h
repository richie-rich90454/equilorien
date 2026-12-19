#pragma once

#include <atomic>
#include <filesystem>
#include <string>
#include <system_error>

namespace equilorien::testing {

// Creates a unique directory under the system temporary directory and removes
// it on destruction.
class TempDirectory {
public:
    explicit TempDirectory(const std::string& tag = "equilorien")
    {
        static std::atomic<unsigned> counter{0};
        path_ = std::filesystem::temp_directory_path()
            / (tag + "-" + std::to_string(counter.fetch_add(1)));
        std::error_code error;
        std::filesystem::remove_all(path_, error);
        std::filesystem::create_directories(path_);
    }

    ~TempDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    TempDirectory(const TempDirectory&) = delete;
    TempDirectory& operator=(const TempDirectory&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }
    [[nodiscard]] std::string string() const { return path_.string(); }

private:
    std::filesystem::path path_;
};

} // namespace equilorien::testing
