#include "Application/DemoWorkspace.h"
#include "Application/Workspace.h"
#include "Core/Uuid.h"
#include "TestHarness.h"

#include <filesystem>
#include <string>

using namespace equilorien;
using namespace equilorien::application;

TEST(demonstration_workspace_uses_the_real_workspace_apis)
{
    const std::filesystem::path directory =
        std::filesystem::path("build") / ("demo-test-" + core::generateUuidV4());
    std::filesystem::create_directories(directory);
    const std::string path = (directory / "demo.db").string();

    {
        auto created = Workspace::createNew(path);
        EXPECT_TRUE(created.hasValue());
        Workspace& workspace = *created.value();
        const auto populated = populateDemonstrationWorkspace(workspace);
        EXPECT_TRUE(populated.hasValue());
        EXPECT_TRUE(populated.value() > 0);

        const auto responsibilities = workspace.listResponsibilities();
        EXPECT_TRUE(responsibilities.hasValue());
        EXPECT_TRUE(!responsibilities.value().empty());
        const auto courses = workspace.listCourses();
        EXPECT_TRUE(courses.hasValue());
        EXPECT_TRUE(!courses.value().empty());
        const auto scenarios = workspace.listScenarios();
        EXPECT_TRUE(scenarios.hasValue());
        EXPECT_TRUE(!scenarios.value().empty());
        EXPECT_EQ(workspace.preference("demo/generated", "0").value(), std::string("1"));
    }

    {
        auto readOnly = Workspace::open(path, true);
        EXPECT_TRUE(readOnly.hasValue());
        const auto refused = populateDemonstrationWorkspace(*readOnly.value());
        EXPECT_FALSE(refused.hasValue());
        EXPECT_TRUE(refused.error().code == core::ErrorCode::Conflict);
    }

    std::filesystem::remove_all(directory);
}
