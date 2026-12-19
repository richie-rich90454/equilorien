#include "Platform/Paths.h"

#include <cctype>
#include <utility>

namespace equilorien::platform {
namespace {

bool isSeparator(char character)
{
    return character == '/' || character == '\\';
}

bool isAsciiLetter(char character)
{
    return (character >= 'A' && character <= 'Z') || (character >= 'a' && character <= 'z');
}

char asciiLower(char character)
{
    return (character >= 'A' && character <= 'Z') ? static_cast<char>(character - 'A' + 'a') : character;
}

bool equalsComponent(const std::string& left, const std::string& right, bool caseInsensitive)
{
    if (left.size() != right.size()) {
        return false;
    }
    for (std::size_t i = 0; i < left.size(); ++i) {
        const char a = caseInsensitive ? asciiLower(left[i]) : left[i];
        const char b = caseInsensitive ? asciiLower(right[i]) : right[i];
        if (a != b) {
            return false;
        }
    }
    return true;
}

bool isWindowsStyleRoot(const std::string& root)
{
    return (!root.empty() && root.front() != '/') || root.rfind("//", 0) == 0;
}

std::string render(const NormalizedPath& path)
{
    std::string text = path.root;
    for (std::size_t i = 0; i < path.components.size(); ++i) {
        if (i != 0) {
            text += '/';
        }
        text += path.components[i];
    }
    if (text.empty()) {
        text = ".";
    }
    return text;
}

} // namespace

core::Result<NormalizedPath> parsePath(const std::string& input)
{
    if (input.empty()) {
        return core::makeError(core::ErrorCode::InvalidArgument, "path is empty");
    }
    if (input.find('\0') != std::string::npos) {
        return core::makeError(core::ErrorCode::InvalidArgument, "path contains a NUL byte");
    }

    NormalizedPath result;
    std::size_t position = 0;

    if (input.size() >= 2 && isSeparator(input[0]) && isSeparator(input[1])) {
        position = 2;
        const std::size_t serverStart = position;
        while (position < input.size() && !isSeparator(input[position])) {
            ++position;
        }
        if (position == serverStart) {
            return core::makeError(core::ErrorCode::InvalidArgument, "UNC path is missing a server name", input);
        }
        const std::string server = input.substr(serverStart, position - serverStart);
        while (position < input.size() && isSeparator(input[position])) {
            ++position;
        }
        const std::size_t shareStart = position;
        while (position < input.size() && !isSeparator(input[position])) {
            ++position;
        }
        if (position == shareStart) {
            return core::makeError(core::ErrorCode::InvalidArgument, "UNC path is missing a share name", input);
        }
        const std::string share = input.substr(shareStart, position - shareStart);
        result.root = "//" + server + "/" + share + "/";
    } else if (input.size() >= 2 && isAsciiLetter(input[0]) && input[1] == ':') {
        const char drive = static_cast<char>(std::toupper(static_cast<unsigned char>(input[0])));
        result.root = std::string(1, drive) + ":/";
        position = 2;
        while (position < input.size() && isSeparator(input[position])) {
            ++position;
        }
    } else if (isSeparator(input[0])) {
        result.root = "/";
        position = 1;
        while (position < input.size() && isSeparator(input[position])) {
            ++position;
        }
    }

    while (position < input.size()) {
        while (position < input.size() && isSeparator(input[position])) {
            ++position;
        }
        if (position >= input.size()) {
            break;
        }
        const std::size_t start = position;
        while (position < input.size() && !isSeparator(input[position])) {
            ++position;
        }
        std::string component = input.substr(start, position - start);
        if (component == ".") {
            continue;
        }
        if (component == "..") {
            return core::makeError(
                core::ErrorCode::InvalidArgument,
                "path traversal component '..' is not allowed",
                input);
        }
        result.components.push_back(std::move(component));
    }

    result.text = render(result);
    return result;
}

core::Result<std::string> normalizePath(const std::string& input)
{
    auto parsed = parsePath(input);
    if (!parsed) {
        return parsed.error();
    }
    return parsed.value().text;
}

bool isWithin(const NormalizedPath& child, const NormalizedPath& parent)
{
    const bool caseInsensitive = isWindowsStyleRoot(child.root) || isWindowsStyleRoot(parent.root);
    if (!equalsComponent(child.root, parent.root, caseInsensitive)) {
        return false;
    }
    if (parent.components.size() > child.components.size()) {
        return false;
    }
    for (std::size_t i = 0; i < parent.components.size(); ++i) {
        if (!equalsComponent(child.components[i], parent.components[i], caseInsensitive)) {
            return false;
        }
    }
    return true;
}

core::Result<std::string> joinPath(const std::string& base, const std::string& child)
{
    auto parsedBase = parsePath(base);
    if (!parsedBase) {
        return parsedBase.error();
    }
    auto parsedChild = parsePath(child);
    if (!parsedChild) {
        return parsedChild.error();
    }
    if (parsedChild.value().isAbsolute()) {
        return core::makeError(core::ErrorCode::InvalidArgument, "child path must be relative", child);
    }

    NormalizedPath combined = parsedBase.value();
    combined.components.insert(
        combined.components.end(),
        parsedChild.value().components.begin(),
        parsedChild.value().components.end());
    combined.text = render(combined);
    return combined.text;
}

core::Result<DatabasePathDecision> validateDatabasePath(
    const std::string& databasePath,
    const std::string& applicationDirectory,
    bool applicationDirectoryWritable,
    DatabaseAccessMode requestedMode)
{
    auto parsedDatabase = parsePath(databasePath);
    if (!parsedDatabase) {
        return parsedDatabase.error();
    }
    auto parsedApplication = parsePath(applicationDirectory);
    if (!parsedApplication) {
        return parsedApplication.error();
    }

    const bool inside = isWithin(parsedDatabase.value(), parsedApplication.value());
    const bool readOnlyApplication = inside && !applicationDirectoryWritable;

    if (readOnlyApplication && requestedMode != DatabaseAccessMode::ReadOnly) {
        return core::makeError(
            core::ErrorCode::Conflict,
            "database path is inside a read-only application directory; "
            "choose a writable location or explicitly open the database read-only",
            databasePath);
    }

    DatabasePathDecision decision;
    decision.normalizedPath = parsedDatabase.value().text;
    decision.insideApplicationDirectory = inside;
    decision.readOnlyBecauseOfApplicationDirectory = readOnlyApplication;
    decision.accessMode = readOnlyApplication ? DatabaseAccessMode::ReadOnly : requestedMode;
    return decision;
}

} // namespace equilorien::platform
