#pragma once

#include "Core/Types.h"
#include "Responsibilities/Responsibility.h"

#include <string>
#include <utility>

namespace equilorien::testing {

inline responsibilities::ResponsibilityId responsibilityId(std::string value)
{
    return responsibilities::ResponsibilityId(std::move(value));
}

inline responsibilities::DependencyId dependencyId(std::string value)
{
    return responsibilities::DependencyId(std::move(value));
}

inline core::Duration minutes(double value)
{
    return core::Duration::fromMinutes(value);
}

} // namespace equilorien::testing
