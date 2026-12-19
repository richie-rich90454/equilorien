#pragma once

#include "Explanations/Templates.h"
#include "Explanations/Trace.h"

#include <string>

namespace equilorien::explanations {

// Renders one explanation level from a single evidence record. Sections whose
// evidence is missing are omitted rather than narrated.
class Renderer {
public:
    explicit Renderer(Translator translator = englishTranslator());

    [[nodiscard]] std::string render(const ExplanationTrace& trace, ExplanationLevel level) const;

private:
    [[nodiscard]] std::string line(
        const std::string& templateId,
        const Placeholders& placeholders) const;

    Translator translator_;
};

[[nodiscard]] std::string renderExplanation(
    const ExplanationTrace& trace,
    ExplanationLevel level,
    Translator translator = englishTranslator());

} // namespace equilorien::explanations
