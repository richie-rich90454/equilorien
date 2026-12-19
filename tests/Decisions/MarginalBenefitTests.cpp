#include "Decisions/MarginalBenefit.h"
#include "TestHarness.h"

#include <optional>

namespace {

using namespace equilorien;
using namespace equilorien::decisions;
using namespace equilorien::core;

class QuadraticBenefit final : public BenefitModel {
public:
    OutcomeEstimate evaluate(
        const responsibilities::Responsibility&,
        const EffortAllocation& effort,
        const EvaluationContext&) const override
    {
        const double t = effort.duration.minutes();
        return OutcomeEstimate{10.0 * t - 0.5 * t * t, std::nullopt, std::nullopt, "points", Availability::Known, "quadratic test model"};
    }
};

class ConstantBenefit final : public BenefitModel {
public:
    OutcomeEstimate evaluate(
        const responsibilities::Responsibility&,
        const EffortAllocation&,
        const EvaluationContext&) const override
    {
        return OutcomeEstimate{5.0, std::nullopt, std::nullopt, "points", Availability::Known, "constant test model"};
    }
};

class UnknownBenefit final : public BenefitModel {
public:
    OutcomeEstimate evaluate(
        const responsibilities::Responsibility&,
        const EffortAllocation&,
        const EvaluationContext&) const override
    {
        return OutcomeEstimate{0.0, std::nullopt, std::nullopt, "points", Availability::Unknown, "no model"};
    }
};

} // namespace

TEST(marginal_benefit_is_a_finite_difference)
{
    QuadraticBenefit model;
    responsibilities::Responsibility responsibility;
    EvaluationContext context;
    const MarginalBenefitRequest request{Duration::fromMinutes(2.0), Duration::fromMinutes(1.0), "study"};

    const auto result = estimateMarginalBenefit(model, responsibility, request, context);
    EXPECT_TRUE(result.hasValue());
    if (result.hasValue()) {
        EXPECT_NEAR(result.value().valuePerMinute, 7.5, 1e-9);
        EXPECT_EQ(result.value().availability, Availability::Known);
        EXPECT_FALSE(result.value().unit.empty());
        EXPECT_FALSE(result.value().basis.empty());
    }
}

TEST(marginal_benefit_rejects_non_positive_delta)
{
    QuadraticBenefit model;
    responsibilities::Responsibility responsibility;
    EvaluationContext context;

    for (const Duration delta : {Duration::zero(), Duration::fromMinutes(-1.0)}) {
        const MarginalBenefitRequest request{Duration::fromMinutes(2.0), delta, "study"};
        const auto result = estimateMarginalBenefit(model, responsibility, request, context);
        EXPECT_FALSE(result.hasValue());
        if (!result.hasValue()) {
            EXPECT_EQ(result.error().code, ErrorCode::InvalidArgument);
        }
    }
}

TEST(marginal_benefit_never_fabricates_when_model_is_unavailable)
{
    UnknownBenefit model;
    responsibilities::Responsibility responsibility;
    EvaluationContext context;
    const MarginalBenefitRequest request{Duration::fromMinutes(2.0), Duration::fromMinutes(1.0), "study"};

    const auto result = estimateMarginalBenefit(model, responsibility, request, context);
    EXPECT_TRUE(result.hasValue());
    if (result.hasValue()) {
        EXPECT_EQ(result.value().availability, Availability::Unknown);
    }
}

TEST(marginal_benefit_treats_numerical_noise_as_zero)
{
    ConstantBenefit model;
    responsibilities::Responsibility responsibility;
    EvaluationContext context;
    const MarginalBenefitRequest request{Duration::fromMinutes(5.0), Duration::fromMinutes(2.0), "review"};

    const auto result = estimateMarginalBenefit(model, responsibility, request, context);
    EXPECT_TRUE(result.hasValue());
    if (result.hasValue()) {
        EXPECT_NEAR(result.value().valuePerMinute, 0.0, 1e-12);
        EXPECT_EQ(result.value().availability, Availability::Known);
    }
}
