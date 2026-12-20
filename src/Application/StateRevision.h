#pragma once

#include <compare>
#include <cstdint>

namespace equilorien::application {

// Monotonic revision of authoritative workspace state. Every successful change
// (execute, undo or redo) advances it. Results computed from an older revision
// must never be applied silently.
class StateRevision {
public:
    constexpr StateRevision() = default;
    explicit constexpr StateRevision(std::uint64_t value) : value_(value) {}

    [[nodiscard]] static constexpr StateRevision initial() { return StateRevision{0}; }
    [[nodiscard]] constexpr StateRevision next() const { return StateRevision{value_ + 1}; }
    [[nodiscard]] constexpr std::uint64_t value() const noexcept { return value_; }

    constexpr auto operator<=>(const StateRevision&) const = default;

private:
    std::uint64_t value_{0};
};

} // namespace equilorien::application
