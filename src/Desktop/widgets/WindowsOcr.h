#pragma once

#include <QString>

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
    static WindowsOcrResult recognize(const QString &imagePath);
};

} // namespace equilorien::desktop
