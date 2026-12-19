#include "Academics/Formula.h"

#include <charconv>
#include <cmath>
#include <system_error>
#include <utility>

namespace equilorien::academics {
namespace {

core::Error formulaError(core::ErrorCode code, std::string message)
{
    return core::makeError(code, std::move(message), "formula");
}

bool isDigit(char c) { return c >= '0' && c <= '9'; }
bool isIdentifierStart(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool isIdentifierPart(char c) { return isIdentifierStart(c) || isDigit(c); }

} // namespace

core::Result<Formula> Formula::parse(std::string text, FormulaLimits limits)
{
    if (text.size() > limits.maxLength) {
        return formulaError(core::ErrorCode::ResourceExhausted,
                            "expression exceeds the maximum length of " + std::to_string(limits.maxLength));
    }
    if (limits.maxNestingDepth < 0) {
        return formulaError(core::ErrorCode::InvalidArgument, "maximum nesting depth must not be negative");
    }

    std::vector<Token> tokens;
    std::size_t index = 0;
    while (index < text.size()) {
        const char c = text[index];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            ++index;
            continue;
        }
        if (isDigit(c) || (c == '.' && index + 1 < text.size() && isDigit(text[index + 1]))) {
            double value = 0.0;
            const auto result = std::from_chars(text.data() + index, text.data() + text.size(), value);
            if (result.ec != std::errc()) {
                return formulaError(core::ErrorCode::Parse, "invalid number at position " + std::to_string(index));
            }
            tokens.push_back(Token{TokenType::Number, value, {}, index});
            index = static_cast<std::size_t>(result.ptr - text.data());
            continue;
        }
        if (isIdentifierStart(c)) {
            const std::size_t start = index;
            while (index < text.size() && isIdentifierPart(text[index])) {
                ++index;
            }
            tokens.push_back(Token{TokenType::Identifier, 0.0, text.substr(start, index - start), start});
            continue;
        }
        TokenType type = TokenType::End;
        switch (c) {
        case '+': type = TokenType::Plus; break;
        case '-': type = TokenType::Minus; break;
        case '*': type = TokenType::Star; break;
        case '/': type = TokenType::Slash; break;
        case '%': type = TokenType::Percent; break;
        case '(': type = TokenType::LeftParen; break;
        case ')': type = TokenType::RightParen; break;
        default:
            return formulaError(core::ErrorCode::Parse,
                                std::string("unexpected character '") + c + "' at position " + std::to_string(index));
        }
        tokens.push_back(Token{type, 0.0, {}, index});
        ++index;
    }
    tokens.push_back(Token{TokenType::End, 0.0, {}, text.size()});

    std::size_t cursor = 0;
    if (const core::Status status = validateExpression(tokens, cursor, 0, limits.maxNestingDepth); !status) {
        return status.error();
    }
    if (tokens[cursor].type != TokenType::End) {
        return formulaError(core::ErrorCode::Parse, "unexpected trailing input at position "
                                                       + std::to_string(tokens[cursor].position));
    }
    return Formula(std::move(text), std::move(tokens));
}

core::Status Formula::validateExpression(const std::vector<Token>& tokens, std::size_t& index, int depth,
                                         int maxDepth)
{
    if (depth > maxDepth) {
        return formulaError(core::ErrorCode::ResourceExhausted, "expression nesting is too deep");
    }
    if (const core::Status status = validateTerm(tokens, index, depth, maxDepth); !status) {
        return status;
    }
    while (tokens[index].type == TokenType::Plus || tokens[index].type == TokenType::Minus) {
        ++index;
        if (const core::Status status = validateTerm(tokens, index, depth, maxDepth); !status) {
            return status;
        }
    }
    return {};
}

core::Status Formula::validateTerm(const std::vector<Token>& tokens, std::size_t& index, int depth, int maxDepth)
{
    if (const core::Status status = validateFactor(tokens, index, depth, maxDepth); !status) {
        return status;
    }
    while (tokens[index].type == TokenType::Star || tokens[index].type == TokenType::Slash
           || tokens[index].type == TokenType::Percent) {
        ++index;
        if (const core::Status status = validateFactor(tokens, index, depth, maxDepth); !status) {
            return status;
        }
    }
    return {};
}

core::Status Formula::validateFactor(const std::vector<Token>& tokens, std::size_t& index, int depth, int maxDepth)
{
    const TokenType type = tokens[index].type;
    if (type == TokenType::Plus || type == TokenType::Minus) {
        ++index;
        return validateFactor(tokens, index, depth, maxDepth);
    }
    if (type == TokenType::Number || type == TokenType::Identifier) {
        ++index;
        return {};
    }
    if (type == TokenType::LeftParen) {
        if (depth + 1 > maxDepth) {
            return formulaError(core::ErrorCode::ResourceExhausted, "expression nesting is too deep");
        }
        ++index;
        if (const core::Status status = validateExpression(tokens, index, depth + 1, maxDepth); !status) {
            return status;
        }
        if (tokens[index].type != TokenType::RightParen) {
            return formulaError(core::ErrorCode::Parse, "missing closing parenthesis");
        }
        ++index;
        return {};
    }
    return formulaError(core::ErrorCode::Parse,
                        "expected a value at position " + std::to_string(tokens[index].position));
}

core::Result<double> Formula::evaluate(const std::map<std::string, double>& variables) const
{
    return evaluate([&variables](const std::string& name) -> std::optional<double> {
        const auto found = variables.find(name);
        if (found == variables.end()) {
            return std::nullopt;
        }
        return found->second;
    });
}

core::Result<double> Formula::evaluate(const VariableResolver& variable) const
{
    std::size_t index = 0;
    auto value = evaluateExpression(tokens_, index, variable, 0);
    if (!value) {
        return value.error();
    }
    if (tokens_[index].type != TokenType::End) {
        return formulaError(core::ErrorCode::Parse, "unexpected trailing input");
    }
    if (!std::isfinite(value.value())) {
        return formulaError(core::ErrorCode::Validation, "expression did not produce a finite value");
    }
    return value;
}

core::Result<double> Formula::evaluateExpression(const std::vector<Token>& tokens, std::size_t& index,
                                                 const VariableResolver& variable, int depth)
{
    auto value = evaluateTerm(tokens, index, variable, depth);
    if (!value) {
        return value.error();
    }
    double accumulator = value.value();
    while (tokens[index].type == TokenType::Plus || tokens[index].type == TokenType::Minus) {
        const bool add = tokens[index].type == TokenType::Plus;
        ++index;
        auto right = evaluateTerm(tokens, index, variable, depth);
        if (!right) {
            return right.error();
        }
        accumulator = add ? accumulator + right.value() : accumulator - right.value();
        if (!std::isfinite(accumulator)) {
            return formulaError(core::ErrorCode::Validation, "arithmetic overflow");
        }
    }
    return accumulator;
}

core::Result<double> Formula::evaluateTerm(const std::vector<Token>& tokens, std::size_t& index,
                                           const VariableResolver& variable, int depth)
{
    auto value = evaluateFactor(tokens, index, variable, depth);
    if (!value) {
        return value.error();
    }
    double accumulator = value.value();
    while (tokens[index].type == TokenType::Star || tokens[index].type == TokenType::Slash
           || tokens[index].type == TokenType::Percent) {
        const TokenType op = tokens[index].type;
        ++index;
        auto right = evaluateFactor(tokens, index, variable, depth);
        if (!right) {
            return right.error();
        }
        const double divisor = right.value();
        if ((op == TokenType::Slash || op == TokenType::Percent) && divisor == 0.0) {
            return formulaError(core::ErrorCode::Validation, "division by zero");
        }
        if (op == TokenType::Star) {
            accumulator *= divisor;
        } else if (op == TokenType::Slash) {
            accumulator /= divisor;
        } else {
            accumulator = std::fmod(accumulator, divisor);
        }
        if (!std::isfinite(accumulator)) {
            return formulaError(core::ErrorCode::Validation, "arithmetic overflow");
        }
    }
    return accumulator;
}

core::Result<double> Formula::evaluateFactor(const std::vector<Token>& tokens, std::size_t& index,
                                             const VariableResolver& variable, int depth)
{
    const Token& token = tokens[index];
    if (token.type == TokenType::Plus || token.type == TokenType::Minus) {
        const bool negate = token.type == TokenType::Minus;
        ++index;
        auto inner = evaluateFactor(tokens, index, variable, depth + 1);
        if (!inner) {
            return inner.error();
        }
        return negate ? -inner.value() : inner.value();
    }
    if (token.type == TokenType::Number) {
        ++index;
        return token.number;
    }
    if (token.type == TokenType::Identifier) {
        const std::string name = token.identifier;
        ++index;
        const std::optional<double> resolved = variable(name);
        if (!resolved.has_value()) {
            return formulaError(core::ErrorCode::NotFound, "unknown variable '" + name + "'");
        }
        return *resolved;
    }
    if (token.type == TokenType::LeftParen) {
        ++index;
        auto inner = evaluateExpression(tokens, index, variable, depth + 1);
        if (!inner) {
            return inner.error();
        }
        if (tokens[index].type != TokenType::RightParen) {
            return formulaError(core::ErrorCode::Parse, "missing closing parenthesis");
        }
        ++index;
        return inner;
    }
    return formulaError(core::ErrorCode::Parse, "expected a value at position " + std::to_string(token.position));
}

} // namespace equilorien::academics
