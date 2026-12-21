#include "widgets/WindowsOcr.h"

#include <QDir>
#include <QFile>
#include <QObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStringList>
#include <QTemporaryFile>
#include <QUuid>

#ifdef Q_OS_WIN
namespace {

// Verified against the Windows OCR engine. One base64 UTF-8 line is printed per
// recognized line so the process boundary cannot mangle punctuation.
const char *const kWindowsOcrScript = R"PS(param([Parameter(Mandatory = $true)][string]$ImagePath)
Add-Type -AssemblyName System.Runtime.WindowsRuntime
$null = [Windows.Media.Ocr.OcrEngine, Windows.Foundation, ContentType = WindowsRuntime]
$null = [Windows.Graphics.Imaging.BitmapDecoder, Windows.Foundation, ContentType = WindowsRuntime]
$null = [Windows.Storage.Streams.InMemoryRandomAccessStream, Windows.Foundation, ContentType = WindowsRuntime]
$null = [Windows.Storage.Streams.DataWriter, Windows.Foundation, ContentType = WindowsRuntime]
$asTaskGeneric = ([System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object {
    $_.Name -eq 'AsTask' -and $_.GetParameters().Count -eq 1 -and
    $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1'
})[0]
function Await($operation, $resultType) {
    $asTask = $asTaskGeneric.MakeGenericMethod($resultType)
    $task = $asTask.Invoke($null, @($operation))
    $task.Wait(-1) | Out-Null
    $task.Result
}
$bytes = [System.IO.File]::ReadAllBytes($ImagePath)
$stream = New-Object Windows.Storage.Streams.InMemoryRandomAccessStream
$writer = New-Object Windows.Storage.Streams.DataWriter($stream)
$writer.WriteBytes($bytes)
$written = Await ($writer.StoreAsync()) ([uint32])
$writer.DetachStream() | Out-Null
$stream.Seek(0)
$decoder = Await ([Windows.Graphics.Imaging.BitmapDecoder]::CreateAsync($stream)) ([Windows.Graphics.Imaging.BitmapDecoder])
$bitmap = Await ($decoder.GetSoftwareBitmapAsync()) ([Windows.Graphics.Imaging.SoftwareBitmap])
$engine = [Windows.Media.Ocr.OcrEngine]::TryCreateFromUserProfileLanguages()
if ($null -eq $engine) { Write-Error "No OCR language is installed"; exit 2 }
$result = Await ($engine.RecognizeAsync($bitmap)) ([Windows.Media.Ocr.OcrResult])
$utf8 = [System.Text.Encoding]::UTF8
foreach ($line in $result.Lines) {
    $normalized = $line.Text.Normalize([System.Text.NormalizationForm]::FormKC)
    Write-Output ([Convert]::ToBase64String($utf8.GetBytes($normalized)))
}
)PS";

// Repairs the spacing OCR introduces around times ("16 : 30 . 17 : 30" becomes
// "16:30-17:30"). It never invents digits; it only removes spaces and maps a
// range separator.
QString normalizeOcrTimetableText(const QString &input)
{
    QString text = input.normalized(QString::NormalizationForm_KC);

    if (text.contains(QLatin1Char(':'))) {
        // Join digits split by spaces, e.g. "1 0 : 30".
        static const QRegularExpression digitGap(QStringLiteral("(\\d)\\s+(\\d)"));
        for (int pass = 0; pass < 3; ++pass) {
            const QString joined = text;
            text.replace(digitGap, QStringLiteral("\\1\\2"));
            if (text == joined) {
                break;
            }
        }
    }

    static const QRegularExpression spacedColon(QStringLiteral("(\\d{1,2})\\s*:\\s*(\\d{2})"));
    text.replace(spacedColon, QStringLiteral("\\1:\\2"));

    static const QRegularExpression timeRange(
        QStringLiteral("(\\d{1,2}:\\d{2})\\s*[.\\x{2013}\\x{2014}]\\s*(\\d{1,2}:\\d{2})"));
    text.replace(timeRange, QStringLiteral("\\1-\\2"));

    // OCR sometimes substitutes a short garbage token for the dash between two
    // times. Only a token of at most three non-digit characters is treated as a
    // range separator; words are left alone.
    static const QRegularExpression noisyRange(
        QStringLiteral("(\\d{1,2}:\\d{2})\\s*[^\\d\\s]{1,3}\\s*(\\d{1,2}:\\d{2})"));
    text.replace(noisyRange, QStringLiteral("\\1-\\2"));

    return text.simplified();
}

} // namespace
#endif

namespace equilorien::desktop {

bool WindowsOcr::isAvailable()
{
#ifdef Q_OS_WIN
    return !QStandardPaths::findExecutable(QStringLiteral("powershell.exe")).isEmpty();
#else
    return false;
#endif
}

WindowsOcrResult WindowsOcr::recognize(const QString &imagePath, const std::function<bool()> &cancelled)
{
    WindowsOcrResult result;
#ifdef Q_OS_WIN
    if (!isAvailable()) {
        result.error = QObject::tr("Windows OCR is not available on this system.");
        return result;
    }
    const QString powershell = QStandardPaths::findExecutable(QStringLiteral("powershell.exe"));

    QTemporaryFile script(QDir::tempPath() + QStringLiteral("/equilorien-ocr-XXXXXX.ps1"));
    if (!script.open()) {
        result.error = QObject::tr("A temporary OCR script could not be written.");
        return result;
    }
    script.write(kWindowsOcrScript);
    script.flush();
    // Copy to a stable path: closing a QTemporaryFile can remove it, and the
    // child process must be able to read the script.
    const QString scriptPath = QDir::tempPath() + QStringLiteral("/equilorien-ocr-%1.ps1")
            .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    if (!QFile::copy(script.fileName(), scriptPath)) {
        result.error = QObject::tr("A temporary OCR script could not be written.");
        return result;
    }

    QProcess process;
    process.start(powershell,
                  {QStringLiteral("-NoProfile"), QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"),
                   QStringLiteral("-File"), scriptPath, QStringLiteral("-ImagePath"), imagePath});
    bool finished = false;
    for (int waited = 0; waited < 60'000; waited += 200) {
        if (cancelled && cancelled()) {
            process.kill();
            process.waitForFinished(2000);
            QFile::remove(scriptPath);
            result.error = QObject::tr("The OCR was cancelled.");
            return result;
        }
        if (process.waitForFinished(200)) {
            finished = true;
            break;
        }
        if (process.state() == QProcess::NotRunning) {
            finished = true;
            break;
        }
    }
    if (!finished) {
        process.kill();
        QFile::remove(scriptPath);
        result.error = QObject::tr("The OCR process did not finish.");
        return result;
    }
    QFile::remove(scriptPath);
    if (process.exitCode() != 0) {
        // Windows PowerShell writes diagnostics in the system code page.
        result.error = QString::fromLocal8Bit(process.readAllStandardError()).trimmed();
        if (result.error.isEmpty()) {
            result.error = QObject::tr("The OCR process failed with exit code %1.").arg(process.exitCode());
        }
        return result;
    }

    const QString output = QString::fromUtf8(process.readAllStandardOutput());
    QStringList lines;
    const QStringList encoded = output.split(QLatin1Char('\n'));
    for (const QString &line : encoded) {
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty()) {
            continue;
        }
        const QByteArray bytes = QByteArray::fromBase64(trimmed.toLatin1());
        lines << normalizeOcrTimetableText(QString::fromUtf8(bytes));
    }
    result.available = true;
    result.text = lines.join(QLatin1Char('\n'));
    return result;
#else
    Q_UNUSED(imagePath)
    result.error = QObject::tr("Windows OCR is only available on Windows.");
    return result;
#endif
}

} // namespace equilorien::desktop
