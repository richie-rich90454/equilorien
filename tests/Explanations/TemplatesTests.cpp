#include "Explanations/Templates.h"
#include "TestHarness.h"

#include <string>

using namespace equilorien::explanations;

TEST(english_templates_exist_for_rendered_sentences)
{
    EXPECT_FALSE(englishTemplate("explanation.title").empty());
    EXPECT_FALSE(englishTemplate("explanation.selected").empty());
    EXPECT_FALSE(englishTemplate("comparison.tie").empty());
    EXPECT_FALSE(englishTemplate("comparison.substantive").empty());
    EXPECT_FALSE(englishTemplate("counterfactual.tie").empty());
    EXPECT_TRUE(englishTemplate("does.not.exist").empty());
}

TEST(placeholders_are_substituted_by_name)
{
    const std::string rendered = substitutePlaceholders(
        "Selected: {action} (source {source})",
        {{"action", "Plan A"}, {"source", "user"}});
    EXPECT_EQ(rendered, std::string("Selected: Plan A (source user)"));
}

TEST(repeated_placeholders_are_all_substituted)
{
    EXPECT_EQ(
        substitutePlaceholders("{x} + {x} = {sum}", {{"x", "2"}, {"sum", "4"}}),
        std::string("2 + 2 = 4"));
}

TEST(unknown_placeholders_stay_visible)
{
    EXPECT_EQ(substitutePlaceholders("{missing}", {}), std::string("{missing}"));
    EXPECT_EQ(
        substitutePlaceholders("kept {known} and {missing}", {{"known", "value"}}),
        std::string("kept value and {missing}"));
}

TEST(placeholder_values_are_not_rescanned)
{
    EXPECT_EQ(
        substitutePlaceholders("{a}", {{"a", "{b}"}, {"b", "nested"}}),
        std::string("{b}"));
}

TEST(translator_falls_back_to_english)
{
    const Translator partial = [](const std::string& templateId) {
        if (templateId == "explanation.selected") {
            return std::string("Ausgewählt: {action}");
        }
        return std::string{};
    };
    EXPECT_EQ(
        resolveTemplate(partial, "explanation.selected"), std::string("Ausgewählt: {action}"));
    EXPECT_EQ(
        resolveTemplate(partial, "explanation.title"),
        englishTemplate("explanation.title"));
}
