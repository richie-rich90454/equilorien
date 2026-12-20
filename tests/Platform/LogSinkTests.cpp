#include "Platform/LogSink.h"
#include "TempDirectory.h"
#include "TestHarness.h"

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

using namespace equilorien;

TEST(rotating_file_sink_writes_redacted_lines)
{
    testing::TempDirectory directory("log-sink");
    const std::string path = directory.string() + "/equilorien.log";
    core::Log& log = core::Log::instance();
    log.clearSinks();
    log.setMinimumLevel(core::LogLevel::Debug);
    log.addSink(std::make_unique<platform::RotatingFileSink>(path));

    log.log(core::LogLevel::Error, core::LogCategory::Import, "import failed",
            {{"path", "C:/data/file.ics"}, {"courseName", "Chemistry"}});
    log.clearSinks();

    std::ifstream file(path);
    const std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    EXPECT_TRUE(content.find("import failed") != std::string::npos);
    EXPECT_TRUE(content.find("C:/data/file.ics") != std::string::npos);
    EXPECT_TRUE(content.find("Chemistry") == std::string::npos);
    EXPECT_TRUE(content.find("[redacted]") != std::string::npos);
}

TEST(rotating_file_sink_rotates_when_full)
{
    testing::TempDirectory directory("log-rotate");
    const std::string path = directory.string() + "/equilorien.log";
    core::Log& log = core::Log::instance();
    log.clearSinks();
    log.setMinimumLevel(core::LogLevel::Debug);
    log.addSink(std::make_unique<platform::RotatingFileSink>(path, 1024, 2));

    const std::string payload(400, 'x');
    for (int index = 0; index < 8; ++index) {
        log.log(core::LogLevel::Info, core::LogCategory::Performance, "slow operation", {{"elapsedMs", payload}});
    }
    log.clearSinks();

    EXPECT_TRUE(std::filesystem::exists(path));
    EXPECT_TRUE(std::filesystem::exists(path + ".1"));
}

TEST(rotating_file_sink_tolerates_an_unusable_path)
{
    core::Log& log = core::Log::instance();
    log.clearSinks();
    log.addSink(std::make_unique<platform::RotatingFileSink>(std::string{}));
    log.log(core::LogLevel::Error, core::LogCategory::Application, "no sink");
    log.clearSinks();
    EXPECT_TRUE(true);
}
