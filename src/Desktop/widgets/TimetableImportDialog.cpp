#include "widgets/TimetableImportDialog.h"

#include <QCheckBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <array>

#include "Interoperability/Ocr.h"
#include "widgets/WindowsOcr.h"

namespace equilorien::desktop {

namespace {

// Optional platform adapter: the Windows engine exposed through the same
// OcrEngine interface as the portable local-process engine. It is only added
// to the selection on Windows where the engine is actually available.
class WindowsOcrEngine final : public interoperability::OcrEngine {
public:
    explicit WindowsOcrEngine(std::function<bool()> cancelled)
        : m_cancelled(std::move(cancelled))
    {
    }

    [[nodiscard]] std::string name() const override { return "windows"; }

    [[nodiscard]] bool isAvailable() const override { return WindowsOcr::isAvailable(); }

    [[nodiscard]] core::Result<interoperability::OcrResult> recognize(std::string_view imagePath) const override
    {
        const WindowsOcrResult result = WindowsOcr::recognize(
            QString::fromUtf8(imagePath.data(), static_cast<int>(imagePath.size())), m_cancelled);
        if (!result.available) {
            return core::makeError(core::ErrorCode::Io, result.error.toStdString());
        }
        interoperability::OcrResult ocr;
        ocr.engineName = name();
        const QStringList lines = result.text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (const QString &line : lines) {
            ocr.lines.push_back(interoperability::OcrLine{line.toStdString(), {}, std::nullopt});
        }
        return ocr;
    }

private:
    std::function<bool()> m_cancelled;
};

QString weekdayName(const std::optional<int> &weekday)
{
    static const std::array<const char *, 7> kNames{
        "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"};
    if (!weekday || *weekday < 1 || *weekday > 7) {
        return {};
    }
    return QString::fromLatin1(kNames[static_cast<std::size_t>(*weekday - 1)]);
}

std::optional<int> weekdayFromName(const QString &text)
{
    static const std::array<const char *, 7> kNames{
        "monday", "tuesday", "wednesday", "thursday", "friday", "saturday", "sunday"};
    const QString lowered = text.trimmed().toLower();
    for (std::size_t index = 0; index < kNames.size(); ++index) {
        const QString name = QString::fromLatin1(kNames[index]);
        if (!lowered.isEmpty() && (lowered == name || name.startsWith(lowered))) {
            return static_cast<int>(index) + 1;
        }
    }
    return std::nullopt;
}

QString timeText(const std::optional<core::LocalTime> &time)
{
    if (!time) {
        return {};
    }
    return QStringLiteral("%1:%2")
        .arg(time->hour, 2, 10, QLatin1Char('0'))
        .arg(time->minute, 2, 10, QLatin1Char('0'));
}

std::optional<core::LocalTime> parseTimeText(const QString &text)
{
    const QStringList parts = text.trimmed().split(QLatin1Char(':'));
    if (parts.size() != 2) {
        return std::nullopt;
    }
    bool hourOk = false;
    bool minuteOk = false;
    const int hour = parts[0].toInt(&hourOk);
    const int minute = parts[1].toInt(&minuteOk);
    if (!hourOk || !minuteOk || hour < 0 || hour > 23 || minute < 0 || minute > 59) {
        return std::nullopt;
    }
    return core::LocalTime{hour, minute, 0};
}

QString stateName(interoperability::CandidateState state)
{
    switch (state) {
    case interoperability::CandidateState::Proposed: return QObject::tr("Proposed");
    case interoperability::CandidateState::Confirmed: return QObject::tr("Confirmed");
    case interoperability::CandidateState::Rejected: return QObject::tr("Rejected");
    }
    return {};
}

} // namespace

TimetableImportDialog::TimetableImportDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Import timetable"));
    resize(860, 620);

    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(10);

    layout->addWidget(new QLabel(
        tr("Recognition proposes entries; nothing is imported until you confirm it. "
           "The image is processed locally and is never uploaded."),
        this));

    m_text = new QPlainTextEdit(this);
    m_text->setPlaceholderText(
        tr("Paste OCR text of a timetable here, or load an image when a local OCR engine is installed. "
           "Day headers like \"Monday\" and rows like \"08:00\" or \"16:30-17:30\" are recognized."));
    m_text->setMinimumHeight(110);
    layout->addWidget(m_text);

    auto *sourceRow = new QHBoxLayout;
    m_loadImage = new QPushButton(tr("Load image..."), this);
    m_recognize = new QPushButton(tr("Recognize"), this);
    m_recognize->setProperty("primary", true);
    sourceRow->addWidget(m_loadImage);
    sourceRow->addWidget(m_recognize);
    sourceRow->addStretch(1);
    layout->addLayout(sourceRow);

    auto *ocrRow = new QHBoxLayout;
    ocrRow->addWidget(new QLabel(tr("OCR executable"), this));
    m_ocrExecutable = new QLineEdit(this);
    m_ocrExecutable->setPlaceholderText(tr("Path to a local OCR program (for example tesseract)"));
    ocrRow->addWidget(m_ocrExecutable, 2);
    m_ocrBrowse = new QPushButton(tr("Browse..."), this);
    ocrRow->addWidget(m_ocrBrowse);
    ocrRow->addWidget(new QLabel(tr("Arguments"), this));
    m_ocrArguments = new QLineEdit(this);
    m_ocrArguments->setPlaceholderText(QStringLiteral("{image} stdout"));
    ocrRow->addWidget(m_ocrArguments, 2);
    m_useWindowsOcr = new QCheckBox(tr("Use the built-in Windows OCR"), this);
    m_useWindowsOcr->setToolTip(tr("Optional Windows-only engine. A configured external executable takes precedence."));
    ocrRow->addWidget(m_useWindowsOcr);
    m_ocrProgress = new QProgressBar(this);
    m_ocrProgress->setRange(0, 100);
    m_ocrProgress->setValue(0);
    m_ocrProgress->setVisible(false);
    m_ocrCancel = new QPushButton(tr("Stop OCR"), this);
    m_ocrCancel->setEnabled(false);
    ocrRow->addWidget(m_ocrProgress, 1);
    ocrRow->addWidget(m_ocrCancel);
    layout->addLayout(ocrRow);
    m_ocrRunner = std::make_unique<application::JobRunner>(1);
    m_ocrTimer = new QTimer(this);
    m_ocrTimer->setInterval(150);
    connect(m_ocrTimer, &QTimer::timeout, this, &TimetableImportDialog::pollOcr);
    connect(m_ocrCancel, &QPushButton::clicked, this, [this] {
        if (m_ocrJob) {
            m_ocrJob->cancel();
            setStatus(tr("Stopping the OCR..."));
        }
    });
    auto *ocrNote = new QLabel(
        tr("OCR always runs locally: the image path is passed to the program you choose and nothing is "
           "uploaded. On Windows the built-in engine is the zero-configuration default."),
        this);
    ocrNote->setWordWrap(true);
    ocrNote->setObjectName(QStringLiteral("pageSubtitle"));
    layout->addWidget(ocrNote);
    loadOcrSettings();

    m_table = new QTableWidget(0, 6, this);
    m_table->setHorizontalHeaderLabels(
        {tr("Day"), tr("Start"), tr("End"), tr("Title"), tr("Flags"), tr("State")});
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    layout->addWidget(m_table, 1);

    auto *reviewRow = new QHBoxLayout;
    m_confirm = new QPushButton(tr("Confirm"), this);
    m_reject = new QPushButton(tr("Reject"), this);
    m_applyEdits = new QPushButton(tr("Apply edits"), this);
    reviewRow->addWidget(m_confirm);
    reviewRow->addWidget(m_reject);
    reviewRow->addWidget(m_applyEdits);
    reviewRow->addStretch(1);
    layout->addLayout(reviewRow);

    m_status = new QLabel(this);
    m_status->setObjectName(QStringLiteral("pageSubtitle"));
    m_status->setWordWrap(true);
    layout->addWidget(m_status);

    auto *buttonRow = new QHBoxLayout;
    buttonRow->addStretch(1);
    auto *cancel = new QPushButton(tr("Cancel"), this);
    m_useConfirmed = new QPushButton(tr("Use confirmed entries"), this);
    m_useConfirmed->setProperty("primary", true);
    buttonRow->addWidget(cancel);
    buttonRow->addWidget(m_useConfirmed);
    layout->addLayout(buttonRow);

    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_loadImage, &QPushButton::clicked, this, &TimetableImportDialog::loadImage);
    connect(m_recognize, &QPushButton::clicked, this, &TimetableImportDialog::recognize);
    connect(m_confirm, &QPushButton::clicked, this, &TimetableImportDialog::confirmSelected);
    connect(m_reject, &QPushButton::clicked, this, &TimetableImportDialog::rejectSelected);
    connect(m_applyEdits, &QPushButton::clicked, this, &TimetableImportDialog::applyEdits);
    connect(m_useConfirmed, &QPushButton::clicked, this, &TimetableImportDialog::useConfirmed);
    connect(m_ocrBrowse, &QPushButton::clicked, this, &TimetableImportDialog::browseForOcrExecutable);
    connect(m_ocrExecutable, &QLineEdit::editingFinished, this, &TimetableImportDialog::saveOcrSettings);
    connect(m_ocrArguments, &QLineEdit::editingFinished, this, &TimetableImportDialog::saveOcrSettings);
    connect(m_useWindowsOcr, &QCheckBox::toggled, this, &TimetableImportDialog::saveOcrSettings);
}

void TimetableImportDialog::loadOcrSettings()
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("Equilorien"),
                       QStringLiteral("Equilorien Desktop"));
    m_ocrExecutable->setText(settings.value(QStringLiteral("ocr/executable")).toString());
    m_ocrArguments->setText(
        settings.value(QStringLiteral("ocr/arguments"), QStringLiteral("{image} stdout")).toString());
    m_useWindowsOcr->setChecked(settings.value(QStringLiteral("ocr/useWindows"), true).toBool());
    if (!WindowsOcr::isAvailable()) {
        m_useWindowsOcr->setChecked(false);
        m_useWindowsOcr->setEnabled(false);
        m_useWindowsOcr->setToolTip(tr("The built-in Windows OCR is not available on this system."));
    }
}

void TimetableImportDialog::saveOcrSettings()
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("Equilorien"),
                       QStringLiteral("Equilorien Desktop"));
    settings.setValue(QStringLiteral("ocr/executable"), m_ocrExecutable->text().trimmed());
    settings.setValue(QStringLiteral("ocr/arguments"), m_ocrArguments->text());
    settings.setValue(QStringLiteral("ocr/useWindows"), m_useWindowsOcr->isChecked());
}

void TimetableImportDialog::browseForOcrExecutable()
{
    const QString path = QFileDialog::getOpenFileName(this, tr("Choose a local OCR executable"));
    if (path.isEmpty()) {
        return;
    }
    m_ocrExecutable->setText(path);
    saveOcrSettings();
}

void TimetableImportDialog::setStatus(const QString &message)
{
    m_status->setText(message);
}

void TimetableImportDialog::loadImage()
{
    const QString path = QFileDialog::getOpenFileName(
        this,
        tr("Choose a timetable image"),
        QString(),
        tr("Images (*.png *.jpg *.jpeg *.bmp *.tif *.tiff)"));
    if (path.isEmpty()) {
        return;
    }

    saveOcrSettings();
    if (m_ocrExecutable->text().trimmed().isEmpty()
        && !(m_useWindowsOcr->isChecked() && WindowsOcr::isAvailable())) {
        QMessageBox::information(
            this,
            tr("OCR unavailable"),
            tr("No local OCR engine is configured. Choose an external executable or enable the built-in "
               "Windows OCR. The image is never uploaded; you can also paste the timetable text into the field."));
        return;
    }
    startOcr(path);
}

void TimetableImportDialog::startOcr(const QString &path)
{
    if (!m_ocrRunner) {
        return;
    }
    if (m_ocrJob) {
        m_ocrJob->cancel();
    }
    const QString executable = m_ocrExecutable->text().trimmed();
    QStringList argumentParts = m_ocrArguments->text().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    const bool useWindows = m_useWindowsOcr->isChecked() && WindowsOcr::isAvailable();

    m_ocrProgress->setVisible(true);
    m_ocrProgress->setRange(0, 0); // busy until OCR reports a result
    m_ocrCancel->setEnabled(true);
    m_loadImage->setEnabled(false);
    m_recognize->setEnabled(false);
    setStatus(tr("Reading the image locally in the background..."));

    m_ocrJob = m_ocrRunner->submit<QString>(
        application::JobSnapshot{application::StateRevision::initial(), path.toStdString()},
        [path, executable, argumentParts, useWindows](application::JobContext &context) -> core::Result<QString> {
            interoperability::OcrEngineSelection selection;
            if (!executable.isEmpty()) {
                selection.localProcess.engineName = QFileInfo(executable).baseName().toStdString();
                selection.localProcess.executable = executable.toStdString();
                for (const QString &argument : argumentParts) {
                    selection.localProcess.arguments.push_back(argument.toStdString());
                }
                selection.runner = [&context](const std::string &program,
                                              const std::vector<std::string> &arguments)
                    -> core::Result<std::string> {
                    QStringList qtArguments;
                    for (const std::string &argument : arguments) {
                        qtArguments << QString::fromStdString(argument);
                    }
                    QProcess process;
                    process.start(QString::fromStdString(program), qtArguments);
                    if (!process.waitForStarted(5000)) {
                        return core::makeError(core::ErrorCode::NotFound,
                                               "the configured OCR executable could not be started");
                    }
                    for (int waited = 0; waited < 60'000; waited += 200) {
                        if (context.cancellation.requested()) {
                            process.kill();
                            process.waitForFinished(2000);
                            return core::makeError(core::ErrorCode::Cancelled, "the OCR was cancelled");
                        }
                        if (process.waitForFinished(200)) {
                            break;
                        }
                        if (process.state() == QProcess::NotRunning) {
                            break;
                        }
                    }
                    if (process.state() != QProcess::NotRunning) {
                        process.kill();
                        return core::makeError(core::ErrorCode::Io, "the OCR process did not finish");
                    }
                    if (process.exitCode() != 0) {
                        return core::makeError(core::ErrorCode::Io,
                                               QString::fromLocal8Bit(process.readAllStandardError())
                                                   .trimmed()
                                                   .toStdString());
                    }
                    return process.readAllStandardOutput().toStdString();
                };
            }
            if (useWindows) {
                selection.platformAdapter = [&context]() -> std::unique_ptr<interoperability::OcrEngine> {
                    return std::make_unique<WindowsOcrEngine>(
                        [&context] { return context.cancellation.requested(); });
                };
                // The portable local-process engine stays the default whenever
                // it is configured; the Windows adapter is only the
                // zero-configuration fallback on Windows.
                selection.preferPlatformAdapter = executable.isEmpty();
            }
            const std::unique_ptr<interoperability::OcrEngine> engine =
                interoperability::makeOcrEngine(std::move(selection));
            const auto recognized = engine->recognize(path.toStdString());
            if (!recognized) {
                return recognized.error();
            }
            QStringList lines;
            for (const auto &line : recognized.value().lines) {
                lines << QString::fromStdString(line.text);
            }
            const QString joined = lines.join(QLatin1Char('\n'));
            if (joined.trimmed().isEmpty()) {
                return core::makeError(core::ErrorCode::NotFound, "the OCR engine produced no text");
            }
            context.progress.report(1.0, "OCR finished");
            return joined;
        });
    m_ocrTimer->start();
}

void TimetableImportDialog::pollOcr()
{
    if (!m_ocrJob) {
        m_ocrTimer->stop();
        return;
    }
    const auto result = m_ocrJob->tryResult();
    if (!result) {
        m_ocrProgress->setValue(static_cast<int>(m_ocrJob->progress() * 100.0));
        return;
    }
    m_ocrTimer->stop();
    m_ocrProgress->setRange(0, 100);
    m_ocrProgress->setValue(0);
    m_ocrProgress->setVisible(false);
    m_ocrCancel->setEnabled(false);
    m_loadImage->setEnabled(true);
    m_recognize->setEnabled(true);
    if (result->state == application::JobState::Completed && result->value) {
        m_text->setPlainText(*result->value);
        setStatus(tr("OCR text loaded. Review it before recognizing."));
    } else if (result->state == application::JobState::Cancelled) {
        setStatus(tr("The OCR was cancelled."));
    } else {
        setStatus(tr("The OCR failed: %1")
                      .arg(result->error ? QString::fromStdString(result->error->message)
                                         : tr("unknown error")));
    }
    m_ocrJob.reset();
}

void TimetableImportDialog::recognize()
{
    std::vector<interoperability::OcrLine> lines;
    const QStringList textLines = m_text->toPlainText().split(QLatin1Char('\n'));
    for (const QString &line : textLines) {
        if (!line.trimmed().isEmpty()) {
            interoperability::OcrLine ocrLine;
            ocrLine.text = line.trimmed().toStdString();
            lines.push_back(std::move(ocrLine));
        }
    }
    if (lines.empty()) {
        setStatus(tr("There is nothing to recognize."));
        return;
    }

    const interoperability::TimetableLayout layout = interoperability::detectTimetableLayout(lines);
    const interoperability::TimetableDetection detection =
        interoperability::recognizeTimetable(lines, layout);
    m_review.emplace(detection.candidates);
    refreshTable();

    QStringList notes;
    for (const auto &note : layout.notes) {
        notes << QString::fromStdString(note);
    }
    for (const auto &note : detection.notes) {
        notes << QString::fromStdString(note);
    }
    setStatus(notes.isEmpty()
        ? tr("%1 candidate(s) proposed. Confirm only the entries you trust.").arg(detection.candidates.size())
        : tr("%1 candidate(s) proposed. %2").arg(detection.candidates.size()).arg(notes.join(QStringLiteral(" "))));
}

void TimetableImportDialog::refreshTable()
{
    m_table->setRowCount(0);
    if (!m_review) {
        return;
    }
    const auto &candidates = m_review->candidates();
    for (std::size_t index = 0; index < candidates.size(); ++index) {
        const auto &candidate = candidates[index];
        m_table->insertRow(static_cast<int>(index));
        QStringList flags;
        for (const auto &flag : candidate.ambiguityFlags) {
            flags << QString::fromStdString(flag);
        }
        const QStringList cells{weekdayName(candidate.weekday),
                                timeText(candidate.start),
                                timeText(candidate.end),
                                QString::fromStdString(candidate.title),
                                flags.join(QStringLiteral(", ")),
                                stateName(candidate.state)};
        for (int column = 0; column < cells.size(); ++column) {
            auto *item = new QTableWidgetItem(cells[column]);
            if (column == 4 || column == 5) {
                item->setFlags(item->flags() & ~Qt::ItemIsEditable);
            }
            m_table->setItem(static_cast<int>(index), column, item);
        }
    }
}

std::optional<interoperability::TimetableCandidate> TimetableImportDialog::candidateAt(int row) const
{
    if (!m_review || row < 0 || static_cast<std::size_t>(row) >= m_review->candidates().size()) {
        return std::nullopt;
    }
    return m_review->candidates()[static_cast<std::size_t>(row)];
}

void TimetableImportDialog::confirmSelected()
{
    if (!m_review) {
        return;
    }
    const int row = m_table->currentRow();
    if (row < 0) {
        setStatus(tr("Select an entry first."));
        return;
    }
    const auto status = m_review->confirm(static_cast<std::size_t>(row));
    if (!status) {
        setStatus(QString::fromStdString(status.error().message));
        return;
    }
    refreshTable();
    setStatus(tr("Entry confirmed."));
}

void TimetableImportDialog::rejectSelected()
{
    if (!m_review) {
        return;
    }
    const int row = m_table->currentRow();
    if (row < 0) {
        setStatus(tr("Select an entry first."));
        return;
    }
    const auto status = m_review->reject(static_cast<std::size_t>(row));
    if (!status) {
        setStatus(QString::fromStdString(status.error().message));
        return;
    }
    refreshTable();
    setStatus(tr("Entry rejected."));
}

void TimetableImportDialog::applyEdits()
{
    if (!m_review) {
        return;
    }
    const int row = m_table->currentRow();
    const auto original = candidateAt(row);
    if (!original) {
        setStatus(tr("Select an entry first."));
        return;
    }
    interoperability::TimetableCandidate updated = *original;
    updated.weekday = weekdayFromName(m_table->item(row, 0)->text());
    updated.start = parseTimeText(m_table->item(row, 1)->text());
    updated.end = parseTimeText(m_table->item(row, 2)->text());
    updated.title = m_table->item(row, 3)->text().toStdString();

    const auto status = m_review->edit(static_cast<std::size_t>(row), std::move(updated));
    if (!status) {
        setStatus(QString::fromStdString(status.error().message));
        return;
    }
    refreshTable();
    setStatus(tr("Edits applied. The entry is proposed again and must be confirmed."));
}

void TimetableImportDialog::useConfirmed()
{
    if (!m_review || m_review->authoritative().empty()) {
        setStatus(tr("Confirm at least one complete entry before importing."));
        return;
    }
    accept();
}

QStringList TimetableImportDialog::confirmedCommitments() const
{
    QStringList result;
    if (!m_review) {
        return result;
    }
    for (const auto &candidate : m_review->authoritative()) {
        const QString title = QString::fromStdString(candidate.title).trimmed();
        result << QStringLiteral("%1: unavailable from %2 to %3%4")
                      .arg(
                          weekdayName(candidate.weekday),
                          timeText(candidate.start),
                          timeText(candidate.end),
                          title.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(title));
    }
    return result;
}

} // namespace equilorien::desktop
