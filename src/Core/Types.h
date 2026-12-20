#pragma once

#include <chrono>
#include <cmath>
#include <compare>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <variant>

namespace equilorien::core {

// Converts seconds expressed as a double to the int64 range without undefined
// behaviour: NaN maps to zero and out-of-range magnitudes saturate. A plain
// static_cast<int64_t> is UB for NaN, infinities and values outside the range.
constexpr std::int64_t clampToSeconds(double value)
{
    constexpr double lower = -9223372036854775808.0; // -2^63
    constexpr double upper = 9223372036854775808.0;  // 2^63 (double(INT64_MAX) rounds here)
    if (value != value) {
        return 0;
    }
    if (value <= lower) {
        return std::numeric_limits<std::int64_t>::min();
    }
    if (value >= upper) {
        return std::numeric_limits<std::int64_t>::max();
    }
    return static_cast<std::int64_t>(value);
}

// Saturating int64 arithmetic, used by Duration so extreme values cannot wrap
// into the opposite sign (signed overflow is undefined behaviour).
constexpr std::int64_t saturatedAdd(std::int64_t a, std::int64_t b)
{
    if (b > 0 && a > std::numeric_limits<std::int64_t>::max() - b) {
        return std::numeric_limits<std::int64_t>::max();
    }
    if (b < 0 && a < std::numeric_limits<std::int64_t>::min() - b) {
        return std::numeric_limits<std::int64_t>::min();
    }
    return a + b;
}

constexpr std::int64_t saturatedSubtract(std::int64_t a, std::int64_t b)
{
    if (b > 0 && a < std::numeric_limits<std::int64_t>::min() + b) {
        return std::numeric_limits<std::int64_t>::min();
    }
    if (b < 0 && a > std::numeric_limits<std::int64_t>::max() + b) {
        return std::numeric_limits<std::int64_t>::max();
    }
    return a - b;
}

// ---------------------------------------------------------------------------
// Strongly typed identifiers
// ---------------------------------------------------------------------------

// Every entity identity is a stable opaque string (UUID in production).
// The tag keeps identifiers from different entity kinds from being mixed up.
template <typename Tag>
class StrongId {
public:
    StrongId() = default;
    explicit StrongId(std::string value) : value_(std::move(value)) {}

    [[nodiscard]] const std::string& value() const noexcept { return value_; }
    [[nodiscard]] bool empty() const noexcept { return value_.empty(); }

    auto operator<=>(const StrongId&) const = default;

private:
    std::string value_;
};

// ---------------------------------------------------------------------------
// Time and duration
// ---------------------------------------------------------------------------

using Instant = std::chrono::sys_seconds;
using Days = std::chrono::days;

// A semantic duration. Minute-level planning is the product requirement, but
// seconds are retained so short administrative work is representable.
class Duration {
public:
    constexpr Duration() = default;
    explicit constexpr Duration(std::chrono::seconds value) : value_(value) {}

    static constexpr Duration fromMinutes(double minutes)
    {
        return Duration(std::chrono::seconds(clampToSeconds(minutes * 60.0 + (minutes < 0 ? -0.5 : 0.5))));
    }
    static constexpr Duration fromSeconds(std::int64_t seconds) { return Duration(std::chrono::seconds(seconds)); }
    static constexpr Duration zero() { return Duration{}; }

    [[nodiscard]] constexpr std::chrono::seconds value() const noexcept { return value_; }
    [[nodiscard]] constexpr double minutes() const noexcept { return static_cast<double>(value_.count()) / 60.0; }
    [[nodiscard]] constexpr std::int64_t seconds() const noexcept { return value_.count(); }
    [[nodiscard]] constexpr bool isZero() const noexcept { return value_.count() == 0; }
    [[nodiscard]] constexpr bool isNegative() const noexcept { return value_.count() < 0; }

    constexpr Duration& operator+=(const Duration& other)
    {
        value_ = std::chrono::seconds(saturatedAdd(value_.count(), other.value_.count()));
        return *this;
    }
    constexpr Duration& operator-=(const Duration& other)
    {
        value_ = std::chrono::seconds(saturatedSubtract(value_.count(), other.value_.count()));
        return *this;
    }
    friend constexpr Duration operator+(Duration a, const Duration b)
    {
        return Duration(std::chrono::seconds(saturatedAdd(a.value_.count(), b.value_.count())));
    }
    friend constexpr Duration operator-(Duration a, const Duration b)
    {
        return Duration(std::chrono::seconds(saturatedSubtract(a.value_.count(), b.value_.count())));
    }
    friend constexpr Duration operator*(Duration a, double factor)
    {
        return Duration(std::chrono::seconds(clampToSeconds(static_cast<double>(a.value_.count()) * factor)));
    }
    friend constexpr auto operator<=>(const Duration&, const Duration&) = default;
    friend constexpr bool operator==(const Duration&, const Duration&) = default;

private:
    std::chrono::seconds value_{0};
};

// ---------------------------------------------------------------------------
// Semantic scalar quantities
// ---------------------------------------------------------------------------

// 0..100 percent.
class Percentage {
public:
    constexpr Percentage() = default;
    explicit constexpr Percentage(double value) : value_(value) {}

    [[nodiscard]] constexpr double value() const noexcept { return value_; }
    [[nodiscard]] static constexpr Percentage clamped(double value)
    {
        return Percentage(value < 0.0 ? 0.0 : (value > 100.0 ? 100.0 : value));
    }
    friend constexpr auto operator<=>(const Percentage&, const Percentage&) = default;

private:
    double value_{0.0};
};

// A change expressed in percentage points (e.g. a grade moving 92% -> 93.3%
// is +1.3 percentage points). Deliberately not interchangeable with Percentage.
class PercentagePoints {
public:
    constexpr PercentagePoints() = default;
    explicit constexpr PercentagePoints(double value) : value_(value) {}

    [[nodiscard]] constexpr double value() const noexcept { return value_; }
    friend constexpr PercentagePoints operator+(PercentagePoints a, PercentagePoints b)
    {
        return PercentagePoints(a.value_ + b.value_);
    }
    friend constexpr PercentagePoints operator-(PercentagePoints a, PercentagePoints b)
    {
        return PercentagePoints(a.value_ - b.value_);
    }
    friend constexpr auto operator<=>(const PercentagePoints&, const PercentagePoints&) = default;

private:
    double value_{0.0};
};

// 0..1 probability. Only construct when a probability model is justified.
class Probability {
public:
    constexpr Probability() = default;
    explicit constexpr Probability(double value) : value_(value < 0.0 ? 0.0 : (value > 1.0 ? 1.0 : value)) {}

    [[nodiscard]] constexpr double value() const noexcept { return value_; }
    [[nodiscard]] constexpr Percentage asPercentage() const noexcept { return Percentage(value_ * 100.0); }

private:
    double value_{0.0};
};

// A raw assessment score expressed in points.
class Score {
public:
    constexpr Score() = default;
    explicit constexpr Score(double points) : points_(points) {}

    [[nodiscard]] constexpr double points() const noexcept { return points_; }
    friend constexpr auto operator<=>(const Score&, const Score&) = default;

private:
    double points_{0.0};
};

// A weight. Weights within one grading policy need not sum to one; the policy
// normalises them according to its own rules.
class Weight {
public:
    constexpr Weight() = default;
    explicit constexpr Weight(double value) : value_(value) {}

    [[nodiscard]] constexpr double value() const noexcept { return value_; }
    friend constexpr Weight operator+(Weight a, Weight b) { return Weight(a.value_ + b.value_); }
    friend constexpr auto operator<=>(const Weight&, const Weight&) = default;

private:
    double value_{0.0};
};

// Monetary amount in minor units of a declared currency.
class Money {
public:
    constexpr Money() = default;
    constexpr Money(std::int64_t minorUnits, std::string currency)
        : minorUnits_(minorUnits), currency_(std::move(currency))
    {}

    [[nodiscard]] constexpr std::int64_t minorUnits() const noexcept { return minorUnits_; }
    [[nodiscard]] const std::string& currency() const noexcept { return currency_; }

private:
    std::int64_t minorUnits_{0};
    std::string currency_;
};

// Ordinal classification (low / medium / high). Ordinals are preferences or
// classifications, never probabilities.
enum class Ordinal {
    VeryLow,
    Low,
    Medium,
    High,
    VeryHigh,
    Critical
};

// The outcome status of any optimization run. A heuristic result is never
// reported as proven optimal, and failing to find a plan is not proof that no
// feasible plan exists.
enum class SolverStatus {
    ProvenOptimal,
    FeasibleWithBound,
    FeasibleHeuristic,
    Infeasible,
    NoFeasibleWithinLimit,
    Cancelled,
    InvalidInput,
    Stale
};

[[nodiscard]] inline const char* toString(SolverStatus status) noexcept
{
    switch (status) {
    case SolverStatus::ProvenOptimal: return "proven optimal";
    case SolverStatus::FeasibleWithBound: return "feasible with bound";
    case SolverStatus::FeasibleHeuristic: return "feasible heuristic";
    case SolverStatus::Infeasible: return "infeasible";
    case SolverStatus::NoFeasibleWithinLimit: return "no feasible plan within limit";
    case SolverStatus::Cancelled: return "cancelled";
    case SolverStatus::InvalidInput: return "invalid input";
    case SolverStatus::Stale: return "stale result";
    }
    return "unknown";
}

// ---------------------------------------------------------------------------
// Availability and provenance of information
// ---------------------------------------------------------------------------

// Unknown must stay distinguishable from zero and from "not applicable".
enum class Availability {
    Known,
    Estimated,
    Defaulted,
    Derived,
    Unknown,
    NotApplicable
};

enum class MetricSource {
    User,
    Observation,
    Preset,
    HistoricalData,
    Derived,
    Imported,
    BuiltInAssumption
};

// An interval around a value with no implied distribution. It records how
// much the value could move, not how likely each point is.
struct MetricUncertainty {
    double lower{0.0};
    double upper{0.0};
    std::string basis;
};

struct Provenance {
    MetricSource source{MetricSource::User};
    std::string author;
    std::optional<Instant> observedAt;
    std::string modelVersion;
    bool userOverridden{false};
    // What the number means and where it applies. A metric without a declared
    // unit is not comparable with one that has a different unit.
    std::string unit;
    std::string context;
    std::optional<MetricUncertainty> uncertainty;
};

// A value that remembers whether it is actually known.
template <typename T>
class Metric {
public:
    Metric() = default;

    static Metric known(T value, Provenance provenance = {})
    {
        Metric m;
        m.value_ = std::move(value);
        m.availability_ = Availability::Known;
        m.provenance_ = std::move(provenance);
        return m;
    }

    static Metric estimated(T value, Provenance provenance = {})
    {
        Metric m = known(std::move(value), std::move(provenance));
        m.availability_ = Availability::Estimated;
        return m;
    }

    static Metric defaulted(T value, Provenance provenance = {})
    {
        Metric m = known(std::move(value), std::move(provenance));
        m.availability_ = Availability::Defaulted;
        return m;
    }

    static Metric derived(T value, Provenance provenance = {})
    {
        Metric m = known(std::move(value), std::move(provenance));
        m.availability_ = Availability::Derived;
        return m;
    }

    static Metric unknown(Provenance provenance = {})
    {
        Metric m;
        m.availability_ = Availability::Unknown;
        m.provenance_ = std::move(provenance);
        return m;
    }

    static Metric notApplicable()
    {
        Metric m;
        m.availability_ = Availability::NotApplicable;
        return m;
    }

    [[nodiscard]] Availability availability() const noexcept { return availability_; }
    [[nodiscard]] bool hasValue() const noexcept { return value_.has_value(); }
    [[nodiscard]] const T& value() const { return *value_; }
    [[nodiscard]] const Provenance& provenance() const noexcept { return provenance_; }

private:
    std::optional<T> value_;
    Availability availability_{Availability::Unknown};
    Provenance provenance_;
};

} // namespace equilorien::core
