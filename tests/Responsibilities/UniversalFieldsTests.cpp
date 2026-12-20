#include "Responsibilities/Responsibility.h"

#include "TestHarness.h"
#include "TestSupport.h"

#include <chrono>
#include <string>

using namespace equilorien::responsibilities;
namespace core = equilorien::core;
using equilorien::testing::responsibilityId;

namespace {

core::Instant instant(int minutes)
{
    return core::Instant{} + std::chrono::minutes(minutes);
}

} // namespace

TEST(UniversalFieldsDefaultToNotDeclared)
{
    Responsibility responsibility;
    responsibility.id = responsibilityId("r1");
    responsibility.title = "Write report";
    EXPECT_TRUE(responsibility.resources.empty());
    EXPECT_TRUE(responsibility.constraints.empty());
    EXPECT_TRUE(responsibility.attachments.empty());
    EXPECT_TRUE(responsibility.provenance.empty());
    EXPECT_TRUE(responsibility.isOpen());
}

TEST(UniversalFieldsCarryResourcesConstraintsAttachmentsProvenance)
{
    Responsibility responsibility;
    responsibility.id = responsibilityId("r1");
    responsibility.title = "Write report";

    responsibility.resources.push_back({"printer", "Printer", 1.0, "device", true, instant(60)});
    responsibility.constraints.push_back(
        {"library-open", ConstraintKind::TimeWindow, "Library hours", true, instant(0), instant(120)});
    responsibility.constraints.push_back(
        {"advisor-approval", ConstraintKind::Approval, "Advisor sign-off", false, std::nullopt, std::nullopt});
    responsibility.attachments.push_back({"draft", "Draft.pdf", "file:///draft.pdf", "application/pdf", instant(30)});
    core::Provenance provenance;
    provenance.source = core::MetricSource::Imported;
    provenance.author = "registrar";
    provenance.observedAt = instant(10);
    provenance.modelVersion = "timetable-v2";
    responsibility.provenance.push_back(provenance);

    EXPECT_EQ(responsibility.resources.size(), std::size_t{1});
    EXPECT_EQ(responsibility.resources.front().unit, std::string("device"));
    EXPECT_TRUE(responsibility.constraints.front().hard);
    EXPECT_FALSE(responsibility.constraints.back().hard);
    EXPECT_EQ(responsibility.attachments.front().mediaType, std::string("application/pdf"));
    EXPECT_EQ(responsibility.provenance.front().source, core::MetricSource::Imported);
    EXPECT_EQ(responsibility.provenance.front().modelVersion, std::string("timetable-v2"));
}

TEST(UniversalFieldsConstraintKindNames)
{
    EXPECT_EQ(std::string(toString(ConstraintKind::TimeWindow)), "time-window");
    EXPECT_EQ(std::string(toString(ConstraintKind::Resource)), "resource");
    EXPECT_EQ(std::string(toString(ConstraintKind::Eligibility)), "eligibility");
    EXPECT_EQ(std::string(toString(ConstraintKind::Approval)), "approval");
    EXPECT_EQ(std::string(toString(ConstraintKind::Location)), "location");
    EXPECT_EQ(std::string(toString(ConstraintKind::Policy)), "policy");
    EXPECT_EQ(std::string(toString(ConstraintKind::Other)), "other");
}
