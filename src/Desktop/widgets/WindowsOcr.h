#pragma once

#include <QString>

#include <functional>

namespace equilorien::desktop {

struct WindowsOcrResult {
    QString text;
    QString error;
    bool available{false};
};

// Local OCR through the engine that ships with Windows (WinRT), driven from a
// short PowerShell script. No engine is downloaded or installed, and the image
// never leaves the machine. Output is normalized for timetable-style text.
class WindowsOcr {
public:
    static bool isAvailable();
    // `cancelled` is polled while the OCR process runs; when it returns true the
    // process is killed and the result reports the cancellation.
    static WindowsOcrResult recognize(const QString &imagePath,
                                      const std::function<bool()> &cancelled = {});
};

} // namespace equilorien::desktop
