#pragma once

#include <functional>
#include <map>
#include <string>

namespace equilorien::explanations {

using Placeholders = std::map<std::string, std::string>;

// Receives a template id and returns the sentence in the target language.
// Returning an empty string means "no translation": the English template is
// used instead, so a partial translator is safe.
using Translator = std::function<std::string(const std::string& templateId)>;

// English sentence table. Returns an empty string for an unknown id.
[[nodiscard]] std::string englishTemplate(const std::string& templateId);
[[nodiscard]] Translator englishTranslator();

// Replaces {name} occurrences. Unknown placeholders are left visible so a
// missing value can never be mistaken for an empty sentence.
[[nodiscard]] std::string substitutePlaceholders(
    const std::string& text,
    const Placeholders& placeholders);

// Resolves a template through the translator, falling back to English.
[[nodiscard]] std::string resolveTemplate(const Translator& translator, const std::string& templateId);

} // namespace equilorien::explanations
