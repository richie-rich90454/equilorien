#pragma once

#include "Responsibilities/Profile.h"

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::responsibilities {

enum class PresetCategory { Academic, Development, Organizational, Personal };

struct PresetGroup {
    PresetCategory category;
    // Stable category id, also used as the profile category string.
    std::string id;
    std::string displayName;
    std::vector<std::string> presetIds;
};

// Built-in responsibility types. A custom type is a composed profile with an
// ordinary string id; it never becomes a new C++ class.
class TypeRegistry {
public:
    static const TypeRegistry& builtIn();

    [[nodiscard]] const ResponsibilityProfile* find(const std::string& id) const;
    [[nodiscard]] const std::vector<ResponsibilityProfile>& all() const;
    [[nodiscard]] std::vector<const ResponsibilityProfile*> byCategory(PresetCategory category) const;
    [[nodiscard]] const std::vector<PresetGroup>& groups() const;
    [[nodiscard]] std::size_t size() const;

    // Resolves a preset and applies overrides. The composed profile records the
    // preset it derived from; versioning is handled by ProfileStore.
    [[nodiscard]] std::optional<ResponsibilityProfile> compose(const std::string& presetId,
                                                              const ProfileOverrides& overrides) const;

private:
    TypeRegistry();

    std::vector<ResponsibilityProfile> profiles_;
    std::map<std::string, std::size_t> index_;
    std::vector<PresetGroup> groups_;
};

[[nodiscard]] const char* toString(PresetCategory category);

} // namespace equilorien::responsibilities
