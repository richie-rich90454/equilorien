#include "Interoperability/Ocr.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <sstream>
#include <utility>

namespace equilorien::interoperability {

namespace {

using core::Error;
using core::ErrorCode;
using core::Result;

std::size_t expectedByteCount(const ImageBuffer& buffer)
{
    return static_cast<std::size_t>(buffer.width) * static_cast<std::size_t>(buffer.height)
           * static_cast<std::size_t>(buffer.channels);
}

Result<ImageBuffer> validate(const ImageBuffer& input)
{
    if (!input.isValid()) {
        return Error{ErrorCode::Validation, "image buffer is empty or its pixel count does not match its size", "image"};
    }
    return input;
}

} // namespace

// ---------------------------------------------------------------------------
// OCR engines
// ---------------------------------------------------------------------------

std::string NullOcrEngine::name() const
{
    return "none";
}

bool NullOcrEngine::isAvailable() const
{
    return false;
}

Result<OcrResult> NullOcrEngine::recognize(std::string_view /*imagePath*/) const
{
    return Error{ErrorCode::Unsupported,
                 "no local OCR engine is available; install one or paste the text instead", "ocr"};
}

LocalProcessOcrEngine::LocalProcessOcrEngine(LocalProcessOcrConfig config, OcrProcessRunner runner)
    : config_(std::move(config)), runner_(std::move(runner))
{
}

std::string LocalProcessOcrEngine::name() const
{
    return config_.engineName.empty() ? std::string("local-process") : config_.engineName;
}

bool LocalProcessOcrEngine::isAvailable() const
{
    return !config_.executable.empty() && static_cast<bool>(runner_);
}

Result<OcrResult> LocalProcessOcrEngine::recognize(std::string_view imagePath) const
{
    if (!isAvailable()) {
        return Error{ErrorCode::Unsupported, "no local OCR engine is configured", "ocr"};
    }
    if (imagePath.empty()) {
        return Error{ErrorCode::InvalidArgument, "image path is empty", "ocr"};
    }
    // Recognition is local-only: a remote reference is refused rather than
    // fetched, so an image can never leave the machine through this path.
    if (imagePath.find("://") != std::string_view::npos) {
        return Error{ErrorCode::InvalidArgument,
                     "OCR accepts local image paths only; remote locations are never fetched or uploaded", "ocr"};
    }

    const std::string path(imagePath);
    std::vector<std::string> arguments;
    bool replaced = false;
    for (const std::string& argument : config_.arguments) {
        std::string expanded = argument;
        std::size_t position = expanded.find("{image}");
        while (position != std::string::npos) {
            expanded.replace(position, 7, path);
            replaced = true;
            position = expanded.find("{image}", position + path.size());
        }
        arguments.push_back(std::move(expanded));
    }
    if (!replaced) {
        arguments.push_back(path);
    }

    Result<std::string> output = runner_(config_.executable, arguments);
    if (!output) {
        return output.error();
    }

    OcrResult result;
    result.engineName = name();
    // shortcut: plain-text output only, upgrade to engine-specific TSV/JSON parsing
    // when per-word boxes and confidence are needed.
    std::istringstream stream(output.value());
    std::string text;
    while (std::getline(stream, text)) {
        if (!text.empty() && text.back() == '\r') {
            text.pop_back();
        }
        if (text.empty()) {
            continue;
        }
        // Plain-text output carries no geometry or confidence. Both stay
        // unknown instead of being invented; richer engines implement
        // OcrEngine directly.
        result.lines.push_back(OcrLine{std::move(text), BoundingBox{}, std::nullopt});
    }
    return result;
}

// ---------------------------------------------------------------------------
// Engine selection
// ---------------------------------------------------------------------------

std::unique_ptr<OcrEngine> makeOcrEngine(OcrEngineSelection selection)
{
    auto local = std::make_unique<LocalProcessOcrEngine>(std::move(selection.localProcess),
                                                        std::move(selection.runner));
    const auto adapter = [&selection]() -> std::unique_ptr<OcrEngine> {
        if (!selection.platformAdapter) {
            return nullptr;
        }
        return selection.platformAdapter();
    };

    if (selection.preferPlatformAdapter) {
        if (auto platform = adapter(); platform && platform->isAvailable()) {
            return platform;
        }
    }
    if (local->isAvailable()) {
        return local;
    }
    if (auto platform = adapter(); platform && platform->isAvailable()) {
        return platform;
    }
    // Nothing configured: an honest NullOcrEngine reports Unsupported.
    return std::make_unique<NullOcrEngine>();
}

// ---------------------------------------------------------------------------
// Image preprocessing
// ---------------------------------------------------------------------------

bool ImageBuffer::isValid() const noexcept
{
    if (width <= 0 || height <= 0) {
        return false;
    }
    if (channels != 1 && channels != 4) {
        return false;
    }
    return pixels.size() == expectedByteCount(*this);
}

std::string BasicImagePreprocessor::name() const
{
    return "basic";
}

Result<ImageBuffer> BasicImagePreprocessor::toGrayscale(const ImageBuffer& input) const
{
    Result<ImageBuffer> valid = validate(input);
    if (!valid) {
        return valid.error();
    }
    if (input.channels == 1) {
        return input;
    }

    ImageBuffer output;
    output.width = input.width;
    output.height = input.height;
    output.channels = 1;
    output.pixels.resize(static_cast<std::size_t>(input.width) * static_cast<std::size_t>(input.height));
    for (std::size_t i = 0; i < output.pixels.size(); ++i) {
        const std::uint8_t red = input.pixels[i * 4];
        const std::uint8_t green = input.pixels[i * 4 + 1];
        const std::uint8_t blue = input.pixels[i * 4 + 2];
        // Rec. 601 luminance, integer arithmetic with rounding.
        output.pixels[i] = static_cast<std::uint8_t>((77u * red + 150u * green + 29u * blue + 128u) >> 8);
    }
    return output;
}

Result<ImageBuffer> BasicImagePreprocessor::threshold(const ImageBuffer& input, int thresholdValue) const
{
    Result<ImageBuffer> valid = validate(input);
    if (!valid) {
        return valid.error();
    }
    if (input.channels != 1) {
        return Error{ErrorCode::Validation, "threshold expects a grayscale image", "image"};
    }
    if (thresholdValue < 0 || thresholdValue > 255) {
        return Error{ErrorCode::InvalidArgument, "threshold must be within 0..255", "image"};
    }

    ImageBuffer output = input;
    for (std::uint8_t& pixel : output.pixels) {
        pixel = pixel < static_cast<std::uint8_t>(thresholdValue) ? 0 : 255;
    }
    return output;
}

Result<ImageBuffer> BasicImagePreprocessor::scale(const ImageBuffer& input, double factor) const
{
    Result<ImageBuffer> valid = validate(input);
    if (!valid) {
        return valid.error();
    }
    if (!std::isfinite(factor) || factor <= 0.0) {
        return Error{ErrorCode::InvalidArgument, "scale factor must be positive", "image"};
    }

    const int width = std::max(1, static_cast<int>(std::lround(static_cast<double>(input.width) * factor)));
    const int height = std::max(1, static_cast<int>(std::lround(static_cast<double>(input.height) * factor)));
    ImageBuffer output;
    output.width = width;
    output.height = height;
    output.channels = input.channels;
    output.pixels.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height)
                         * static_cast<std::size_t>(input.channels));

    for (int y = 0; y < height; ++y) {
        const int sourceY = std::min(input.height - 1, y * input.height / height);
        for (int x = 0; x < width; ++x) {
            const int sourceX = std::min(input.width - 1, x * input.width / width);
            for (int channel = 0; channel < input.channels; ++channel) {
                const std::size_t source = (static_cast<std::size_t>(sourceY) * input.width + sourceX)
                                               * input.channels
                                           + channel;
                const std::size_t destination = (static_cast<std::size_t>(y) * width + x) * input.channels + channel;
                output.pixels[destination] = input.pixels[source];
            }
        }
    }
    return output;
}

} // namespace equilorien::interoperability
