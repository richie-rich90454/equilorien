#include "Interoperability/Json.h"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <system_error>
#include <unordered_set>

namespace equilorien::interoperability {

namespace {

using core::Error;
using core::ErrorCode;
using core::Result;

bool isDigit(int c)
{
    return c >= '0' && c <= '9';
}

int hexDigit(int c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

std::size_t utf8SequenceLength(unsigned char lead)
{
    if (lead >= 0xC2 && lead <= 0xDF) {
        return 2;
    }
    if (lead >= 0xE0 && lead <= 0xEF) {
        return 3;
    }
    if (lead >= 0xF0 && lead <= 0xF4) {
        return 4;
    }
    return 0;
}

bool validUtf8At(std::string_view text, std::size_t position, std::size_t length)
{
    const auto lead = static_cast<unsigned char>(text[position]);
    for (std::size_t i = 1; i < length; ++i) {
        if ((static_cast<unsigned char>(text[position + i]) & 0xC0) != 0x80) {
            return false;
        }
    }
    if (length == 3) {
        const auto second = static_cast<unsigned char>(text[position + 1]);
        if (lead == 0xE0 && second < 0xA0) {
            return false; // overlong
        }
        if (lead == 0xED && second > 0x9F) {
            return false; // surrogate
        }
    } else if (length == 4) {
        const auto second = static_cast<unsigned char>(text[position + 1]);
        if (lead == 0xF0 && second < 0x90) {
            return false; // overlong
        }
        if (lead == 0xF4 && second > 0x8F) {
            return false; // above U+10FFFF
        }
    }
    return true;
}

void appendUtf8(std::string& out, std::uint32_t codePoint)
{
    if (codePoint < 0x80) {
        out.push_back(static_cast<char>(codePoint));
    } else if (codePoint < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (codePoint >> 6)));
        out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    } else if (codePoint < 0x10000) {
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

class Parser {
public:
    Parser(std::string_view text, const JsonLimits& limits) : text_(text), limits_(limits) {}

    Result<JsonValue> parse()
    {
        if (text_.size() > limits_.maxBytes) {
            return Error{ErrorCode::ResourceExhausted, "JSON document exceeds the maximum size", location(0)};
        }
        Result<JsonValue> value = parseValue();
        if (!value) {
            return value.error();
        }
        skipWhitespace();
        if (position_ != text_.size()) {
            return fail("unexpected trailing characters");
        }
        return value.take();
    }

private:
    int peek() const
    {
        return position_ < text_.size() ? static_cast<unsigned char>(text_[position_]) : -1;
    }

    void skipWhitespace()
    {
        while (position_ < text_.size()) {
            const char c = text_[position_];
            if (c != ' ' && c != '\t' && c != '\n' && c != '\r') {
                break;
            }
            ++position_;
        }
    }

    std::string location(std::size_t position) const
    {
        std::size_t line = 1;
        std::size_t column = 1;
        for (std::size_t i = 0; i < position && i < text_.size(); ++i) {
            if (text_[i] == '\n') {
                ++line;
                column = 1;
            } else {
                ++column;
            }
        }
        return "JSON line " + std::to_string(line) + " column " + std::to_string(column);
    }

    Error fail(std::string message) const
    {
        return Error{ErrorCode::Parse, std::move(message), location(position_)};
    }

    Error limitExceeded(std::string message) const
    {
        return Error{ErrorCode::ResourceExhausted, std::move(message), location(position_)};
    }

    bool consume(std::string_view literal)
    {
        if (text_.substr(position_, literal.size()) != literal) {
            return false;
        }
        position_ += literal.size();
        return true;
    }

    Result<JsonValue> parseValue()
    {
        skipWhitespace();
        if (position_ >= text_.size()) {
            return fail("unexpected end of input");
        }
        if (++nodes_ > limits_.maxNodes) {
            return limitExceeded("JSON document has too many values");
        }
        switch (peek()) {
        case '{':
            return parseObject();
        case '[':
            return parseArray();
        case '"': {
            Result<std::string> string = parseString();
            if (!string) {
                return string.error();
            }
            return JsonValue(string.take());
        }
        case 't':
            if (consume("true")) {
                return JsonValue(true);
            }
            return fail("invalid literal, expected 'true'");
        case 'f':
            if (consume("false")) {
                return JsonValue(false);
            }
            return fail("invalid literal, expected 'false'");
        case 'n':
            if (consume("null")) {
                return JsonValue();
            }
            return fail("invalid literal, expected 'null'");
        default:
            return parseNumber();
        }
    }

    Result<std::uint32_t> parseHex4(std::uint32_t& value)
    {
        std::uint32_t result = 0;
        for (int i = 0; i < 4; ++i) {
            const int digit = position_ < text_.size() ? hexDigit(static_cast<unsigned char>(text_[position_])) : -1;
            if (digit < 0) {
                return fail("expected four hexadecimal digits in unicode escape");
            }
            result = (result << 4) | static_cast<std::uint32_t>(digit);
            ++position_;
        }
        value = result;
        return result;
    }

    Result<std::string> parseString()
    {
        ++position_; // opening quote
        std::string out;
        while (true) {
            if (position_ >= text_.size()) {
                return fail("unterminated string");
            }
            const auto c = static_cast<unsigned char>(text_[position_]);
            if (c == '"') {
                ++position_;
                return out;
            }
            if (c == '\\') {
                ++position_;
                if (position_ >= text_.size()) {
                    return fail("unterminated escape sequence");
                }
                const char escape = text_[position_++];
                switch (escape) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    std::uint32_t codePoint = 0;
                    Result<std::uint32_t> high = parseHex4(codePoint);
                    if (!high) {
                        return high.error();
                    }
                    if (codePoint >= 0xD800 && codePoint <= 0xDBFF) {
                        if (!consume("\\u")) {
                            return fail("high surrogate without a low surrogate");
                        }
                        std::uint32_t low = 0;
                        Result<std::uint32_t> lowResult = parseHex4(low);
                        if (!lowResult) {
                            return lowResult.error();
                        }
                        if (low < 0xDC00 || low > 0xDFFF) {
                            return fail("invalid low surrogate");
                        }
                        codePoint = 0x10000 + ((codePoint - 0xD800) << 10) + (low - 0xDC00);
                    } else if (codePoint >= 0xDC00 && codePoint <= 0xDFFF) {
                        return fail("unexpected low surrogate");
                    }
                    appendUtf8(out, codePoint);
                    break;
                }
                default:
                    return fail("invalid escape sequence");
                }
            } else if (c < 0x20) {
                return fail("unescaped control character in string");
            } else if (c < 0x80) {
                out.push_back(static_cast<char>(c));
                ++position_;
            } else {
                const std::size_t length = utf8SequenceLength(c);
                if (length == 0 || position_ + length > text_.size() || !validUtf8At(text_, position_, length)) {
                    return fail("invalid UTF-8 in string");
                }
                out.append(text_.substr(position_, length));
                position_ += length;
            }
            if (out.size() > limits_.maxStringBytes) {
                return limitExceeded("JSON string exceeds the maximum length");
            }
        }
    }

    Result<JsonValue> parseNumber()
    {
        const std::size_t start = position_;
        if (peek() == '-') {
            ++position_;
        }
        if (peek() == '0') {
            ++position_;
        } else if (peek() >= '1' && peek() <= '9') {
            while (isDigit(peek())) {
                ++position_;
            }
        } else {
            return fail("invalid value");
        }
        if (peek() == '.') {
            ++position_;
            if (!isDigit(peek())) {
                return fail("expected a digit after the decimal point");
            }
            while (isDigit(peek())) {
                ++position_;
            }
        }
        if (peek() == 'e' || peek() == 'E') {
            ++position_;
            if (peek() == '+' || peek() == '-') {
                ++position_;
            }
            if (!isDigit(peek())) {
                return fail("expected a digit in the exponent");
            }
            while (isDigit(peek())) {
                ++position_;
            }
        }
        double value = 0.0;
        const char* begin = text_.data() + start;
        const char* end = text_.data() + position_;
        const auto [pointer, error] = std::from_chars(begin, end, value);
        if (error != std::errc() || pointer != end || !std::isfinite(value)) {
            return fail("number is out of range");
        }
        return JsonValue(value);
    }

    Result<JsonValue> parseArray()
    {
        if (depth_ >= limits_.maxDepth) {
            return limitExceeded("JSON maximum nesting depth exceeded");
        }
        ++depth_;
        ++position_; // '['
        JsonValue::Array items;
        skipWhitespace();
        if (peek() == ']') {
            ++position_;
            --depth_;
            return JsonValue(std::move(items));
        }
        while (true) {
            Result<JsonValue> value = parseValue();
            if (!value) {
                return value.error();
            }
            items.push_back(value.take());
            skipWhitespace();
            if (peek() == ',') {
                ++position_;
                continue;
            }
            if (peek() == ']') {
                ++position_;
                break;
            }
            return fail("expected ',' or ']'");
        }
        --depth_;
        return JsonValue(std::move(items));
    }

    Result<JsonValue> parseObject()
    {
        if (depth_ >= limits_.maxDepth) {
            return limitExceeded("JSON maximum nesting depth exceeded");
        }
        ++depth_;
        ++position_; // '{'
        JsonValue::Object object;
        std::unordered_set<std::string> keys;
        skipWhitespace();
        if (peek() == '}') {
            ++position_;
            --depth_;
            return JsonValue(std::move(object));
        }
        while (true) {
            skipWhitespace();
            if (peek() != '"') {
                return fail("expected an object key string");
            }
            Result<std::string> key = parseString();
            if (!key) {
                return key.error();
            }
            skipWhitespace();
            if (peek() != ':') {
                return fail("expected ':' after object key");
            }
            ++position_;
            Result<JsonValue> value = parseValue();
            if (!value) {
                return value.error();
            }
            if (!limits_.allowDuplicateKeys && !keys.insert(key.value()).second) {
                return fail("duplicate object key '" + key.value() + "'");
            }
            object.emplace_back(key.take(), value.take());
            skipWhitespace();
            if (peek() == ',') {
                ++position_;
                continue;
            }
            if (peek() == '}') {
                ++position_;
                break;
            }
            return fail("expected ',' or '}'");
        }
        --depth_;
        return JsonValue(std::move(object));
    }

    std::string_view text_;
    JsonLimits limits_;
    std::size_t position_{0};
    std::size_t depth_{0};
    std::size_t nodes_{0};
};

void appendEscapedString(std::string& out, std::string_view value)
{
    static constexpr char kHex[] = "0123456789abcdef";
    out.push_back('"');
    for (const unsigned char c : value) {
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
                out += "\\u00";
                out.push_back(kHex[c >> 4]);
                out.push_back(kHex[c & 0x0F]);
            } else {
                out.push_back(static_cast<char>(c));
            }
        }
    }
    out.push_back('"');
}

void appendNumber(std::string& out, double value)
{
    if (!std::isfinite(value)) {
        out += "null";
        return;
    }
    char buffer[64];
    const auto [pointer, error] = std::to_chars(buffer, buffer + sizeof(buffer), value);
    if (error != std::errc()) {
        out += "null";
        return;
    }
    out.append(buffer, pointer);
}

void appendIndent(std::string& out, int level)
{
    out.append(static_cast<std::size_t>(level) * 2, ' ');
}

void writeValue(std::string& out, const JsonValue& value, bool pretty, int level)
{
    switch (value.type()) {
    case JsonValue::Type::Null:
        out += "null";
        break;
    case JsonValue::Type::Boolean:
        out += (*value.asBoolean() ? "true" : "false");
        break;
    case JsonValue::Type::Number:
        appendNumber(out, *value.asNumber());
        break;
    case JsonValue::Type::String:
        appendEscapedString(out, *value.asString());
        break;
    case JsonValue::Type::Array: {
        const JsonValue::Array& items = *value.asArray();
        if (items.empty()) {
            out += "[]";
            break;
        }
        out.push_back('[');
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (pretty) {
                out.push_back('\n');
                appendIndent(out, level + 1);
            }
            writeValue(out, items[i], pretty, level + 1);
            if (i + 1 < items.size()) {
                out.push_back(',');
            }
        }
        if (pretty) {
            out.push_back('\n');
            appendIndent(out, level);
        }
        out.push_back(']');
        break;
    }
    case JsonValue::Type::Object: {
        const JsonValue::Object& members = *value.asObject();
        if (members.empty()) {
            out += "{}";
            break;
        }
        out.push_back('{');
        for (std::size_t i = 0; i < members.size(); ++i) {
            if (pretty) {
                out.push_back('\n');
                appendIndent(out, level + 1);
            }
            appendEscapedString(out, members[i].first);
            out.push_back(':');
            if (pretty) {
                out.push_back(' ');
            }
            writeValue(out, members[i].second, pretty, level + 1);
            if (i + 1 < members.size()) {
                out.push_back(',');
            }
        }
        if (pretty) {
            out.push_back('\n');
            appendIndent(out, level);
        }
        out.push_back('}');
        break;
    }
    }
}

} // namespace

JsonValue::Type JsonValue::type() const noexcept
{
    switch (data_.index()) {
    case 0: return Type::Null;
    case 1: return Type::Boolean;
    case 2: return Type::Number;
    case 3: return Type::String;
    case 4: return Type::Array;
    case 5: return Type::Object;
    default: return Type::Null;
    }
}

std::optional<bool> JsonValue::asBoolean() const
{
    if (const bool* value = std::get_if<bool>(&data_)) {
        return *value;
    }
    return std::nullopt;
}

std::optional<double> JsonValue::asNumber() const
{
    if (const double* value = std::get_if<double>(&data_)) {
        return *value;
    }
    return std::nullopt;
}

std::optional<std::int64_t> JsonValue::asInteger() const
{
    const double* value = std::get_if<double>(&data_);
    if (value == nullptr || !std::isfinite(*value) || std::floor(*value) != *value) {
        return std::nullopt;
    }
    constexpr double kMin = -9223372036854775808.0;
    constexpr double kMaxExclusive = 9223372036854775808.0;
    if (*value < kMin || *value >= kMaxExclusive) {
        return std::nullopt;
    }
    return static_cast<std::int64_t>(*value);
}

const JsonValue* JsonValue::find(std::string_view key) const
{
    const Object* members = asObject();
    if (members == nullptr) {
        return nullptr;
    }
    for (const auto& member : *members) {
        if (member.first == key) {
            return &member.second;
        }
    }
    return nullptr;
}

std::size_t JsonValue::size() const noexcept
{
    if (const auto* items = std::get_if<Array>(&data_)) {
        return items->size();
    }
    if (const auto* members = std::get_if<Object>(&data_)) {
        return members->size();
    }
    if (const auto* text = std::get_if<std::string>(&data_)) {
        return text->size();
    }
    return 0;
}

JsonValue& JsonValue::set(std::string key, JsonValue value)
{
    if (!isObject()) {
        data_ = Object{};
    }
    Object& members = *asObject();
    for (auto& member : members) {
        if (member.first == key) {
            member.second = std::move(value);
            return *this;
        }
    }
    members.emplace_back(std::move(key), std::move(value));
    return *this;
}

JsonValue& JsonValue::push(JsonValue value)
{
    if (!isArray()) {
        data_ = Array{};
    }
    asArray()->push_back(std::move(value));
    return *this;
}

core::Result<JsonValue> parseJson(std::string_view text, const JsonLimits& limits)
{
    Parser parser(text, limits);
    return parser.parse();
}

std::string serializeJson(const JsonValue& value, bool pretty)
{
    std::string out;
    writeValue(out, value, pretty, 0);
    if (pretty) {
        out.push_back('\n');
    }
    return out;
}

} // namespace equilorien::interoperability
