#pragma once

#include "Core/Result.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace equilorien::interoperability {

// Pixel rectangle in the source image, in image coordinates. Engines that
// cannot report geometry leave it zeroed rather than guessing.
struct BoundingBox {
    double x{0.0};
    double y{0.0};
    double width{0.0};
    double height{0.0};

    friend bool operator==(const BoundingBox&, const BoundingBox&) = default;
};

struct OcrLine {
    std::string text;
    BoundingBox box;
    // 0..1 when the engine reports it, nullopt when it does not. It is never
    // filled in with a made-up value.
    std::optional<double> confidence;

    friend bool operator==(const OcrLine&, const OcrLine&) = default;
};

struct OcrResult {
    std::string engineName;
    std::vector<OcrLine> lines;

    friend bool operator==(const OcrResult&, const OcrResult&) = default;
};

// Recognition always runs locally. An implementation must never upload the
// image to a third-party service.
class OcrEngine {
public:
    virtual ~OcrEngine() = default;

    [[nodiscard]] virtual std::string name() const = 0;
    [[nodiscard]] virtual bool isAvailable() const = 0;
    // imagePath is a local file path. Returns Unsupported when no local engine
    // is installed. Never fabricates lines.
    [[nodiscard]] virtual core::Result<OcrResult> recognize(std::string_view imagePath) const = 0;
};

// Honest placeholder used when no OCR engine is configured.
class NullOcrEngine final : public OcrEngine {
public:
    [[nodiscard]] std::string name() const override;
    [[nodiscard]] bool isAvailable() const override;
    [[nodiscard]] core::Result<OcrResult> recognize(std::string_view imagePath) const override;
};

// Runs an already-installed OCR binary. Nothing is bundled or downloaded. The
// platform layer supplies the runner (it may start a local process); this
// module only composes arguments and reads plain-text output.
using OcrProcessRunner = std::function<core::Result<std::string>(
    const std::string& executable, const std::vector<std::string>& arguments)>;

struct LocalProcessOcrConfig {
    std::string engineName{"tesseract"};
    std::string executable;
    // "{image}" is replaced with the local image path. When no argument
    // contains it, the path is appended as the last argument.
    std::vector<std::string> arguments;
};

// Optional adapter boundary. isAvailable only reports that an executable and
// a runner are configured; the runner must report NotFound when the binary is
// not actually installed.
class LocalProcessOcrEngine final : public OcrEngine {
public:
    LocalProcessOcrEngine(LocalProcessOcrConfig config, OcrProcessRunner runner);

    [[nodiscard]] std::string name() const override;
    [[nodiscard]] bool isAvailable() const override;
    [[nodiscard]] core::Result<OcrResult> recognize(std::string_view imagePath) const override;

private:
    LocalProcessOcrConfig config_;
    OcrProcessRunner runner_;
};

// ---------------------------------------------------------------------------
// Engine selection
// ---------------------------------------------------------------------------

// Chooses the OCR engine without putting platform code in the core. The local
// process engine is the default path on every platform: it is used whenever it
// is configured. A platform adapter (for example the Windows engine) is
// optional, is supplied by the platform layer, and is only used when the
// caller explicitly prefers it or the local process engine is unavailable.
// Every engine receives a local image path; no selection ever uploads it.
struct OcrEngineSelection {
    LocalProcessOcrConfig localProcess;
    OcrProcessRunner runner;
    // May be empty on platforms without a built-in engine.
    std::function<std::unique_ptr<OcrEngine>()> platformAdapter;
    // When true the platform adapter is tried first, if available.
    bool preferPlatformAdapter{false};
};

// Always returns an engine. When nothing is available the result is a
// NullOcrEngine, which reports Unsupported instead of fabricating lines.
[[nodiscard]] std::unique_ptr<OcrEngine> makeOcrEngine(OcrEngineSelection selection);

// ---------------------------------------------------------------------------
// Image preprocessing
// ---------------------------------------------------------------------------

// 8-bit interleaved pixels: 1 channel (grayscale) or 4 channels (RGBA). The Qt
// layer converts a QImage into this form; this module never links Qt and adds
// no image library.
struct ImageBuffer {
    int width{0};
    int height{0};
    int channels{0};
    std::vector<std::uint8_t> pixels;

    [[nodiscard]] bool isValid() const noexcept;

    friend bool operator==(const ImageBuffer&, const ImageBuffer&) = default;
};

// Every operation returns a new buffer and reports why it failed instead of
// silently returning the input.
class ImagePreprocessor {
public:
    virtual ~ImagePreprocessor() = default;

    [[nodiscard]] virtual std::string name() const = 0;
    [[nodiscard]] virtual core::Result<ImageBuffer> toGrayscale(const ImageBuffer& input) const = 0;
    [[nodiscard]] virtual core::Result<ImageBuffer> threshold(const ImageBuffer& input, int threshold) const = 0;
    [[nodiscard]] virtual core::Result<ImageBuffer> scale(const ImageBuffer& input, double factor) const = 0;
};

// Standard-library implementation for headless use and tests.
class BasicImagePreprocessor final : public ImagePreprocessor {
public:
    [[nodiscard]] std::string name() const override;
    [[nodiscard]] core::Result<ImageBuffer> toGrayscale(const ImageBuffer& input) const override;
    [[nodiscard]] core::Result<ImageBuffer> threshold(const ImageBuffer& input, int threshold) const override;
    [[nodiscard]] core::Result<ImageBuffer> scale(const ImageBuffer& input, double factor) const override;
};

} // namespace equilorien::interoperability
