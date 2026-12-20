#include "Academics/Communication.h"

#include "TestHarness.h"

#include <chrono>

using namespace equilorien::academics;
namespace core = equilorien::core;

namespace {

const core::Instant kNow{};

core::Instant after(double minutes)
{
    return kNow + std::chrono::seconds(static_cast<long long>(minutes * 60.0));
}

CommunicationRequest request()
{
    CommunicationRequest result;
    result.id = "c1";
    result.recipient = "supervisor";
    result.purpose = "confirm dataset access";
    result.timeToSend = core::Duration::fromMinutes(3);
    result.expectedResponseTime = core::Duration::fromMinutes(2 * 24 * 60);
    result.dependentActivityLeadTime = core::Duration::fromMinutes(10);
    return result;
}

} // namespace

TEST(CommunicationSeparatesSendWaitAndProceedTimes)
{
    const auto timeline = planCommunication(request(), kNow);
    EXPECT_TRUE(timeline.hasValue());
    if (!timeline.hasValue()) {
        return;
    }
    const CommunicationTimeline& value = timeline.value();
    EXPECT_EQ(value.timeUntilSent.minutes(), 3.0);
    EXPECT_EQ(value.waitingForResponse.minutes(), 2880.0);
    EXPECT_EQ(value.timeUntilDependentProceeds.minutes(), 2893.0);
    EXPECT_EQ(value.sentAt, after(3));
    EXPECT_EQ(value.expectedResponseAt, after(3 + 2880));
    EXPECT_EQ(value.dependentCanProceedAt, after(3 + 2880 + 10));
    EXPECT_NEAR(value.priorityScore, 3.0, 1e-12);
}

TEST(CommunicationDeadlineIsAConstraintOnTheReply)
{
    CommunicationRequest withDeadline = request();
    withDeadline.responseDeadline = after(3 * 24 * 60);
    const auto timeline = planCommunication(withDeadline, kNow);
    EXPECT_TRUE(timeline.hasValue());
    if (!timeline.hasValue()) {
        return;
    }
    EXPECT_FALSE(timeline.value().deadlineAtRisk);
    EXPECT_EQ(timeline.value().deadlineSlack->minutes(), 1437.0);
    EXPECT_TRUE(timeline.value().latestSendAt.has_value());
    EXPECT_EQ(*timeline.value().latestSendAt, after(3 * 24 * 60 - 2 * 24 * 60 - 10));

    CommunicationRequest tight = request();
    tight.responseDeadline = after(60);
    const auto risky = planCommunication(tight, kNow);
    EXPECT_TRUE(risky.hasValue());
    if (risky.hasValue()) {
        EXPECT_TRUE(risky.value().deadlineAtRisk);
        EXPECT_TRUE(risky.value().latestSendAt < kNow);
    }
}

TEST(CommunicationRespectsWindows)
{
    CommunicationRequest windowed = request();
    windowed.communicationWindows = {core::Interval(after(60), after(120))};
    const auto timeline = planCommunication(windowed, kNow);
    EXPECT_TRUE(timeline.hasValue());
    if (!timeline.hasValue()) {
        return;
    }
    EXPECT_EQ(timeline.value().waitForWindow.minutes(), 60.0);
    EXPECT_EQ(timeline.value().timeUntilSent.minutes(), 63.0);
    EXPECT_EQ(timeline.value().sendStart, after(60));

    CommunicationRequest tooShort = request();
    tooShort.communicationWindows = {core::Interval(kNow, after(1))};
    EXPECT_FALSE(planCommunication(tooShort, kNow).hasValue());
}

TEST(CommunicationFollowUp)
{
    CommunicationRequest withFollowUp = request();
    withFollowUp.followUpRequired = true;
    withFollowUp.followUpAfter = core::Duration::fromMinutes(2 * 24 * 60);
    const auto timeline = planCommunication(withFollowUp, kNow);
    EXPECT_TRUE(timeline.hasValue());
    if (timeline.hasValue()) {
        EXPECT_TRUE(timeline.value().followUpAt.has_value());
        EXPECT_EQ(*timeline.value().followUpAt, after(3 + 2 * 24 * 60));
    }
}

TEST(CommunicationRejectsNegativeDurations)
{
    CommunicationRequest negative = request();
    negative.timeToSend = core::Duration::fromMinutes(-1);
    EXPECT_FALSE(planCommunication(negative, kNow).hasValue());
}
