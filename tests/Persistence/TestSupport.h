#pragma once

#include "Persistence/Connection.h"
#include "Persistence/Database.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <system_error>

namespace equilorien::testing {

// Creates a unique scratch directory under the current working directory
// (the build tree when run through ctest) and removes it on destruction.
// Tests must never touch user data.
class TempDir {
public:
    TempDir()
    {
        static std::atomic<unsigned> counter{0};
        std::random_device device;
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::current_path() / "persistence-test-tmp"
            / ("case-" + std::to_string(stamp) + "-" + std::to_string(device()) + "-"
               + std::to_string(counter++));
        std::filesystem::create_directories(path_);
    }

    ~TempDir()
    {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }

    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const { return path_; }

    [[nodiscard]] std::string file(const std::string& name) const
    {
        return (path_ / name).string();
    }

private:
    std::filesystem::path path_;
};

// A fresh Equilorien database in a scratch directory with one open connection.
// `reopen()` exercises durability without losing the path.
class PersistenceFixture {
public:
    explicit PersistenceFixture(const std::string& name = "workspace.db") : path_(directory_.file(name))
    {
        const auto created = persistence::createNewDatabase(path_);
        if (!created) {
            throw std::runtime_error(created.error().describe());
        }
        open();
    }

    PersistenceFixture(const PersistenceFixture&) = delete;
    PersistenceFixture& operator=(const PersistenceFixture&) = delete;

    [[nodiscard]] persistence::Connection& connection() { return *connection_; }
    [[nodiscard]] const std::string& path() const { return path_; }

    void reopen()
    {
        connection_->close();
        open();
    }

private:
    void open()
    {
        auto opened = persistence::Connection::open(path_, persistence::OpenMode::ReadWrite);
        if (!opened) {
            throw std::runtime_error(opened.error().describe());
        }
        // Keep the Connection object at the same address so repositories
        // holding a reference stay valid across reopen.
        if (connection_) {
            *connection_ = std::move(opened.value());
        } else {
            connection_ = std::make_unique<persistence::Connection>(std::move(opened.value()));
        }
    }

    TempDir directory_;
    std::string path_;
    std::unique_ptr<persistence::Connection> connection_;
};

} // namespace equilorien::testing
