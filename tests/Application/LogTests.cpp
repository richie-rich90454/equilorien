#include "Core/Log.h"
#include "TestHarness.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace equilorien;
using namespace equilorien::core;

TEST(log_redacts_sensitive_fields)
{
    Log& log = Log::instance();
    log.setMinimumLevel(LogLevel::Debug);
    log.log(LogLevel::Info, LogCategory::Database, "workspace opened",
            {{"path", "C:/data/equilorien.db"},
             {"responsibilityTitle", "Chemistry essay"},
             {"grade", "92"},
             {"attachmentPath", "C:/private/essay.pdf"},
             {"durationMs", "12"}});
    const LogEntry entry = log.entries().back();
    EXPECT_EQ(entry.fields.at(0).value, std::string("C:/data/equilorien.db"));
    EXPECT_EQ(entry.fields.at(1).value, std::string("[redacted]"));
    EXPECT_EQ(entry.fields.at(2).value, std::string("[redacted]"));
    EXPECT_EQ(entry.fields.at(3).value, std::string("[redacted]"));
    EXPECT_EQ(entry.fields.at(4).value, std::string("12"));
}

TEST(log_sensitive_key_classification)
{
    EXPECT_TRUE(Log::isSensitiveKey("title"));
    EXPECT_TRUE(Log::isSensitiveKey("attachmentPath"));
    EXPECT_TRUE(Log::isSensitiveKey("participantEmail"));
    EXPECT_TRUE(Log::isSensitiveKey("calendarEvent"));
    EXPECT_FALSE(Log::isSensitiveKey("path"));
    EXPECT_FALSE(Log::isSensitiveKey("elapsedMs"));
    EXPECT_FALSE(Log::isSensitiveKey("workerCount"));
}

TEST(log_diagnostic_report_contains_no_private_values)
{
    Log& log = Log::instance();
    log.setMinimumLevel(LogLevel::Debug);
    log.log(LogLevel::Warning, LogCategory::Migration,
            "schema migration completed", {{"fromVersion", "3"}, {"toVersion", "4"}});
    log.log(LogLevel::Error, LogCategory::Solver,
            "solver failed", {{"responsibilityTitle", "Secret appointment"}, {"status", "Infeasible"}});

    const std::string report = log.diagnosticReport();
    EXPECT_TRUE(report.find("schema migration completed") != std::string::npos);
    EXPECT_TRUE(report.find("fromVersion=3") != std::string::npos);
    EXPECT_TRUE(report.find("Secret appointment") == std::string::npos);
    EXPECT_TRUE(report.find("[redacted]") != std::string::npos);
    EXPECT_TRUE(report.find("status=Infeasible") != std::string::npos);
}

TEST(log_level_filters_entries)
{
    Log& log = Log::instance();
    log.setMinimumLevel(LogLevel::Warning);
    const std::size_t before = log.entries().size();
    log.log(LogLevel::Info, LogCategory::Application, "ignored");
    EXPECT_EQ(log.entries().size(), before);
    log.log(LogLevel::Error, LogCategory::Application, "kept");
    EXPECT_EQ(log.entries().size(), before + 1);
    log.setMinimumLevel(LogLevel::Debug);
}

TEST(log_exports_a_reviewable_report)
{
    Log& log = Log::instance();
    log.setMinimumLevel(LogLevel::Debug);
    log.log(LogLevel::Error, LogCategory::Import, "import failed", {{"courseName", "Private course"}});
    const std::filesystem::path path = std::filesystem::temp_directory_path()
        / ("equilorien-diagnostics-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())
           + ".txt");
    const auto status = log.exportDiagnostics(path.string());
    EXPECT_TRUE(status.ok());
    std::ifstream file(path);
    const std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    EXPECT_TRUE(content.find("Equilorien diagnostic report") != std::string::npos);
    EXPECT_TRUE(content.find("import failed") != std::string::npos);
    EXPECT_TRUE(content.find("Private course") == std::string::npos);
    std::error_code error;
    std::filesystem::remove(path, error);
}

TEST(log_export_rejects_an_empty_path)
{
    const auto status = Log::instance().exportDiagnostics("");
    EXPECT_FALSE(status.ok());
    EXPECT_TRUE(status.error().code == ErrorCode::InvalidArgument);
}
