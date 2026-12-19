#include "Coordination/Json.h"

#include <cmath>
#include <cstdint>
#include <iomanip>
#include <sstream>

namespace equilorien::coordination::detail {

namespace {

void appendUtf8(std::string& out, std::uint32_t codePoint)
{
    if (codePoint <= 0x7F) {
        out.push_back(static_cast<char>(codePoint));
    } else if (codePoint <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (codePoint >> 6)));
        out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    } else if (codePoint <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (codePoint >> 12)));
        out.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (codePoint >> 18)));
        out.push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    }
}

std::string quote(const std::string& text)
{
    std::string out = "\"";
    for (const unsigned char c : text) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                std::ostringstream escape;
                escape << "\\u" << std::hex << std::setw(4) << std::setfill('0') << static_cast<int>(c);
                out += escape.str();
            } else {
                out.push_back(static_cast<char>(c));
            }
        }
    }
    out += '"';
    return out;
}

std::string formatNumber(double value)
{
    std::ostringstream stream;
    if (std::isfinite(value) && std::floor(value) == value && std::fabs(value) < 1e15) {
        stream << std::fixed << std::setprecision(0) << value;
    } else {
        stream << std::setprecision(15) << value;
    }
    return stream.str();
}

class JsonParser {
public:
    explicit JsonParser(std::string_view text) : text_(text) {}

    std::optional<JsonValue> parse(std::string& error)
    {
        skipWhitespace();
        auto value = parseValue(error);
        if (!value) {
            return std::nullopt;
        }
        skipWhitespace();
        if (position_ != text_.size()) {
            error = "trailing characters at offset " + std::to_string(position_);
            return std::nullopt;
        }
        return value;
    }

private:
    void skipWhitespace()
    {
        while (position_ < text_.size()) {
            const char c = text_[position_];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                ++position_;
            } else {
                break;
            }
        }
    }

    std::optional<char> peek() const
    {
        if (position_ >= text_.size()) {
            return std::nullopt;
        }
        return text_[position_];
    }

    std::optional<JsonValue> parseValue(std::string& error)
    {
        const auto c = peek();
        if (!c) {
            error = "unexpected end of input";
            return std::nullopt;
        }
        switch (*c) {
        case '{': return parseObject(error);
        case '[': return parseArray(error);
        case '"': {
            auto text = parseString(error);
            if (!text) {
                return std::nullopt;
            }
            return JsonValue(std::move(*text));
        }
        case 't':
            if (matchLiteral("true")) {
                return JsonValue(true);
            }
            error = "invalid literal at offset " + std::to_string(position_);
            return std::nullopt;
        case 'f':
            if (matchLiteral("false")) {
                return JsonValue(false);
            }
            error = "invalid literal at offset " + std::to_string(position_);
            return std::nullopt;
        case 'n':
            if (matchLiteral("null")) {
                return JsonValue(nullptr);
            }
            error = "invalid literal at offset " + std::to_string(position_);
            return std::nullopt;
        default:
            if (*c == '-' || (*c >= '0' && *c <= '9')) {
                return parseNumber(error);
            }
            error = std::string("unexpected character '") + *c + "' at offset " + std::to_string(position_);
            return std::nullopt;
        }
    }

    bool matchLiteral(std::string_view literal)
    {
        if (text_.substr(position_, literal.size()) != literal) {
            return false;
        }
        position_ += literal.size();
        return true;
    }

    std::optional<std::string> parseString(std::string& error)
    {
        if (peek() != '"') {
            error = "expected string at offset " + std::to_string(position_);
            return std::nullopt;
        }
        ++position_;
        std::string out;
        while (position_ < text_.size()) {
            const char c = text_[position_++];
            if (c == '"') {
                return out;
            }
            if (c == '\\') {
                if (position_ >= text_.size()) {
                    error = "unterminated escape sequence";
                    return std::nullopt;
                }
                const char escaped = text_[position_++];
                switch (escaped) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    auto unit = parseHex4(error);
                    if (!unit) {
                        return std::nullopt;
                    }
                    std::uint32_t codePoint = *unit;
                    if (codePoint >= 0xD800 && codePoint <= 0xDBFF) {
                        if (text_.substr(position_, 2) != "\\u") {
                            error = "high surrogate without low surrogate";
                            return std::nullopt;
                        }
                        position_ += 2;
                        auto low = parseHex4(error);
                        if (!low) {
                            return std::nullopt;
                        }
                        if (*low < 0xDC00 || *low > 0xDFFF) {
                            error = "invalid low surrogate";
                            return std::nullopt;
                        }
                        codePoint = 0x10000 + ((codePoint - 0xD800) << 10) + (*low - 0xDC00);
                    } else if (codePoint >= 0xDC00 && codePoint <= 0xDFFF) {
                        error = "unexpected low surrogate";
                        return std::nullopt;
                    }
                    appendUtf8(out, codePoint);
                    break;
                }
                default:
                    error = "invalid escape sequence";
                    return std::nullopt;
                }
            } else if (static_cast<unsigned char>(c) < 0x20) {
                error = "unescaped control character in string";
                return std::nullopt;
            } else {
                out.push_back(c);
            }
        }
        error = "unterminated string";
        return std::nullopt;
    }

    std::optional<std::uint32_t> parseHex4(std::string& error)
    {
        if (position_ + 4 > text_.size()) {
            error = "truncated unicode escape";
            return std::nullopt;
        }
        std::uint32_t value = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = text_[position_++];
            value <<= 4;
            if (c >= '0' && c <= '9') {
                value |= static_cast<std::uint32_t>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                value |= static_cast<std::uint32_t>(c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                value |= static_cast<std::uint32_t>(c - 'A' + 10);
            } else {
                error = "invalid hex digit in unicode escape";
                return std::nullopt;
            }
        }
        return value;
    }

    std::optional<JsonValue> parseNumber(std::string& error)
    {
        const std::size_t start = position_;
        if (peek() == '-') {
            ++position_;
        }
        std::size_t digits = 0;
        while (peek() && *peek() >= '0' && *peek() <= '9') {
            ++position_;
            ++digits;
        }
        if (digits == 0) {
            error = "invalid number at offset " + std::to_string(start);
            return std::nullopt;
        }
        if (peek() == '.') {
            ++position_;
            std::size_t fraction = 0;
            while (peek() && *peek() >= '0' && *peek() <= '9') {
                ++position_;
                ++fraction;
            }
            if (fraction == 0) {
                error = "invalid fraction at offset " + std::to_string(start);
                return std::nullopt;
            }
        }
        if (peek() == 'e' || peek() == 'E') {
            ++position_;
            if (peek() == '+' || peek() == '-') {
                ++position_;
            }
            std::size_t exponent = 0;
            while (peek() && *peek() >= '0' && *peek() <= '9') {
                ++position_;
                ++exponent;
            }
            if (exponent == 0) {
                error = "invalid exponent at offset " + std::to_string(start);
                return std::nullopt;
            }
        }
        const std::string token(text_.substr(start, position_ - start));
        try {
            return JsonValue(std::stod(token));
        } catch (...) {
            error = "number out of range: " + token;
            return std::nullopt;
        }
    }

    std::optional<JsonValue> parseArray(std::string& error)
    {
        ++position_; // [
        JsonValue::Array array;
        skipWhitespace();
        if (peek() == ']') {
            ++position_;
            return JsonValue(std::move(array));
        }
        while (true) {
            skipWhitespace();
            auto value = parseValue(error);
            if (!value) {
                return std::nullopt;
            }
            array.push_back(std::move(*value));
            skipWhitespace();
            const auto c = peek();
            if (c == ',') {
                ++position_;
                continue;
            }
            if (c == ']') {
                ++position_;
                return JsonValue(std::move(array));
            }
            error = "expected ',' or ']' at offset " + std::to_string(position_);
            return std::nullopt;
        }
    }

    std::optional<JsonValue> parseObject(std::string& error)
    {
        ++position_; // {
        JsonValue::Object object;
        skipWhitespace();
        if (peek() == '}') {
            ++position_;
            return JsonValue(std::move(object));
        }
        while (true) {
            skipWhitespace();
            auto key = parseString(error);
            if (!key) {
                return std::nullopt;
            }
            skipWhitespace();
            if (peek() != ':') {
                error = "expected ':' at offset " + std::to_string(position_);
                return std::nullopt;
            }
            ++position_;
            skipWhitespace();
            auto value = parseValue(error);
            if (!value) {
                return std::nullopt;
            }
            object.emplace(std::move(*key), std::move(*value));
            skipWhitespace();
            const auto c = peek();
            if (c == ',') {
                ++position_;
                continue;
            }
            if (c == '}') {
                ++position_;
                return JsonValue(std::move(object));
            }
            error = "expected ',' or '}' at offset " + std::to_string(position_);
            return std::nullopt;
        }
    }

    std::string_view text_;
    std::size_t position_{0};
};

} // namespace

std::string JsonValue::serialize() const
{
    switch (type()) {
    case Type::Null: return "null";
    case Type::Bool: return asBool() ? "true" : "false";
    case Type::Number: return formatNumber(asNumber());
    case Type::String: return quote(asString());
    case Type::Array: {
        std::string out = "[";
        const auto& array = asArray();
        for (std::size_t i = 0; i < array.size(); ++i) {
            if (i != 0) {
                out += ',';
            }
            out += array[i].serialize();
        }
        out += ']';
        return out;
    }
    case Type::Object: {
        std::string out = "{";
        bool first = true;
        for (const auto& [key, value] : asObject()) {
            if (!first) {
                out += ',';
            }
            first = false;
            out += quote(key);
            out += ':';
            out += value.serialize();
        }
        out += '}';
        return out;
    }
    }
    return "null";
}

core::Result<JsonValue> JsonValue::parse(std::string_view text)
{
    JsonParser parser(text);
    std::string error;
    auto value = parser.parse(error);
    if (!value) {
        return core::makeError(core::ErrorCode::Parse, error.empty() ? "invalid JSON" : error, "json");
    }
    return std::move(*value);
}

} // namespace equilorien::coordination::detail
