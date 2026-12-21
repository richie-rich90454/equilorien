#pragma once

#include "Application/JobRunner.h"
#include "Interoperability/Timetable.h"

#include <QDialog>
#include <QStringList>

#include <memory>
#include <optional>

class QLabel;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;
class QLineEdit;
class QCheckBox;
class QProgressBar;
class QTimer;

namespace equilorien::desktop {

// Review-gated timetable import. OCR text is only ever a proposal: a candidate
// becomes authoritative after the user confirms it, and only confirmed entries
// are handed back for availability import. The original image never leaves the
// machine; OCR runs through a locally installed engine if one exists.
class TimetableImportDialog : public QDialog {
    Q_OBJECT
public:
    explicit TimetableImportDialog(QWidget *parent = nullptr);

    // One line per confirmed commitment, in the deterministic pasted-text shape
    // understood by the coordination availability parser.
    QStringList confirmedCommitments() const;

private:
    void loadImage();
    // Submits the OCR to the bounded job runner and polls it from a timer.
    void startOcr(const QString &path);
    void pollOcr();
    void recognize();
    void refreshTable();
    void confirmSelected();
    void rejectSelected();
    void applyEdits();
    void useConfirmed();
    void loadOcrSettings();
    void saveOcrSettings();
    void browseForOcrExecutable();
    std::optional<interoperability::TimetableCandidate> candidateAt(int row) const;
    void setStatus(const QString &message);

    QPlainTextEdit *m_text = nullptr;
    QTableWidget *m_table = nullptr;
    QLabel *m_status = nullptr;
    QPushButton *m_loadImage = nullptr;
    QPushButton *m_recognize = nullptr;
    QPushButton *m_confirm = nullptr;
    QPushButton *m_reject = nullptr;
    QPushButton *m_applyEdits = nullptr;
    QPushButton *m_useConfirmed = nullptr;
    QLineEdit *m_ocrExecutable = nullptr;
    QLineEdit *m_ocrArguments = nullptr;
    QPushButton *m_ocrBrowse = nullptr;
    QCheckBox *m_useWindowsOcr = nullptr;
    QProgressBar *m_ocrProgress = nullptr;
    QPushButton *m_ocrCancel = nullptr;
    QTimer *m_ocrTimer = nullptr;
    // Declared before the runner so the runner is destroyed first and can see
    // (and cancel) the outstanding job in its shutdown.
    std::shared_ptr<application::Job<QString>> m_ocrJob;
    std::unique_ptr<application::JobRunner> m_ocrRunner;
    std::optional<interoperability::TimetableReview> m_review;
};

} // namespace equilorien::desktop
