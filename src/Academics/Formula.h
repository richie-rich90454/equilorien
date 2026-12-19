#pragma once

#include "Core/Result.h"

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::academics {

struct FormulaLimits {
    std::size_t maxLength{512};
    int maxNestingDepth{32};
};

// A constrained arithmetic expression: decimal numbers, identifiers,
// + - * / %, parentheses and unary signs. It cannot execute code, call
// anything or perform I/O; identifiers only resolve through the supplied
// variable table. Parsing validates the whole expression up front and the
// text length and parenthesis nesting are bounded.
class Formula {
public:
    using VariableResolver = std::function<std::optional<double>(const std::string&)>;

    [[nodiscard]] static core::Result<Formula> parse(std::string text, FormulaLimits limits = {});

    [[nodiscard]] core::Result<double> evaluate(const std::map<std::string, double>& variables) const;
    [[nodiscard]] core::Result<double> evaluate(const VariableResolver& variable) const;

    [[nodiscard]] const std::string& text() const noexcept { return text_; }

private:
    enum class TokenType {
        Number,
        Identifier,
        Plus,
        Minus,
        Star,
        Slash,
        Percent,
        LeftParen,
        RightParen,
        End
    };

    struct Token {
        TokenType type{TokenType::End};
        double number{0.0};
        std::string identifier;
        std::size_t position{0};
    };

    Formula(std::string text, std::vector<Token> tokens)
        : text_(std::move(text)), tokens_(std::move(tokens))
    {
    }

    static core::Result<double> evaluateExpression(const std::vector<Token>& tokens, std::size_t& index,
                                                   const VariableResolver& variable, int depth);
    static core::Result<double> evaluateTerm(const std::vector<Token>& tokens, std::size_t& index,
                                             const VariableResolver& variable, int depth);
    static core::Result<double> evaluateFactor(const std::vector<Token>& tokens, std::size_t& index,
                                               const VariableResolver& variable, int depth);
    static core::Status validateExpression(const std::vector<Token>& tokens, std::size_t& index, int depth,
                                           int maxDepth);
    static core::Status validateTerm(const std::vector<Token>& tokens, std::size_t& index, int depth, int maxDepth);
    static core::Status validateFactor(const std::vector<Token>& tokens, std::size_t& index, int depth,
                                       int maxDepth);

    std::string text_;
    std::vector<Token> tokens_;
};

} // namespace equilorien::academics
