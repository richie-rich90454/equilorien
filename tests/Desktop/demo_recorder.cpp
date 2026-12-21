// Deterministic demo driver.
//
// Opens the real MainWindow over a real SQLite workspace, executes a scripted
// sequence of user actions, synchronizes on observable widget state and streams
// every rendered frame to ffmpeg. It never imitates the interface and never
// waits on an arbitrary sleep: a hold repeats the *current rendered state* for a
// fixed number of frames, and a wait polls widget text with a bounded timeout.
//
// Usage:
//   demo_recorder --script <file.json> --seed-only --database <db>
//   demo_recorder --script <file.json> --chapter <index|id> --database <db> --out <clip.mp4>
//   demo_recorder --script <file.json> --list-chapters
//   demo_recorder --script <file.json> --chapter <index> --database <db> --frames <dir>

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QSettings>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTableView>
#include <QTextStream>
#include <QThread>
#include <QTimer>
#include <QtTest/QTest>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>

#include "Application/Workspace.h"
#include "app/MainWindow.h"
#include "core/ApplicationWorkspaceFacade.h"
#include "demo_datasets.h"

using namespace equilorien;
using namespace equilorien::desktop;

namespace {

constexpr int kWidth = 1920;
constexpr int kHeight = 1080;
constexpr int kFps = 30;

void logLine(const QString &line)
{
    QTextStream(stdout) << line << Qt::endl;
}

void logError(const QString &line)
{
    QTextStream(stderr) << line << Qt::endl;
}

QString argValue(const QStringList &arguments, const QString &name, const QString &fallback = QString())
{
    const int index = arguments.indexOf(name);
    if (index >= 0 && index + 1 < arguments.size()) {
        return arguments.at(index + 1);
    }
    return fallback;
}

bool hasFlag(const QStringList &arguments, const QString &name)
{
    return arguments.contains(name);
}

// -- frame output -----------------------------------------------------------

class FrameSink {
public:
    bool open(const QString &output, const QString &framesDirectory, const QString &assPath)
    {
        m_framesDirectory = framesDirectory;
        if (m_framesDirectory.isEmpty()) {
            const QFileInfo outputInfo(output);
            m_process.setWorkingDirectory(outputInfo.absolutePath());
            QStringList filter;
            if (!assPath.isEmpty()) {
                filter << QStringLiteral("-vf") << QStringLiteral("ass=%1").arg(QFileInfo(assPath).fileName());
            }
            QStringList arguments{
                QStringLiteral("-hide_banner"), QStringLiteral("-loglevel"), QStringLiteral("error"),
                QStringLiteral("-y"),
                QStringLiteral("-f"), QStringLiteral("rawvideo"),
                QStringLiteral("-pixel_format"), QStringLiteral("rgba"),
                QStringLiteral("-video_size"), QStringLiteral("%1x%2").arg(kWidth).arg(kHeight),
                QStringLiteral("-framerate"), QString::number(kFps),
                QStringLiteral("-i"), QStringLiteral("-"),
                QStringLiteral("-an"),
            };
            arguments << filter;
            arguments << QStringLiteral("-c:v") << QStringLiteral("libx264")
                      << QStringLiteral("-preset") << QStringLiteral("veryfast")
                      << QStringLiteral("-crf") << QStringLiteral("18")
                      << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p")
                      << QStringLiteral("-movflags") << QStringLiteral("+faststart")
                      << outputInfo.fileName();
            m_process.setProgram(QStringLiteral("ffmpeg"));
            m_process.setArguments(arguments);
            m_process.setProcessChannelMode(QProcess::ForwardedErrorChannel);
            m_process.start();
            if (!m_process.waitForStarted(15000)) {
                logError(QStringLiteral("ffmpeg could not be started: %1").arg(m_process.errorString()));
                return false;
            }
        } else {
            QDir().mkpath(m_framesDirectory);
        }
        return true;
    }

    bool write(const QImage &image)
    {
        const QImage frame = image.convertToFormat(QImage::Format_RGBA8888);
        if (m_framesDirectory.isEmpty()) {
            for (int y = 0; y < frame.height(); ++y) {
                const char *line = reinterpret_cast<const char *>(frame.constScanLine(y));
                if (m_process.write(line, frame.width() * 4) != frame.width() * 4) {
                    logError(QStringLiteral("writing a frame to ffmpeg failed"));
                    return false;
                }
            }
        } else {
            const QString path = QStringLiteral("%1/frame-%2.png")
                                     .arg(m_framesDirectory)
                                     .arg(m_frameCount, 6, 10, QLatin1Char('0'));
            if (!frame.save(path)) {
                logError(QStringLiteral("saving %1 failed").arg(path));
                return false;
            }
        }
        ++m_frameCount;
        return true;
    }

    bool close()
    {
        if (m_framesDirectory.isEmpty()) {
            m_process.closeWriteChannel();
            if (!m_process.waitForFinished(120000)) {
                logError(QStringLiteral("ffmpeg did not finish"));
                return false;
            }
            if (m_process.exitStatus() != QProcess::NormalExit || m_process.exitCode() != 0) {
                logError(QStringLiteral("ffmpeg exited with %1").arg(m_process.exitCode()));
                return false;
            }
        }
        return true;
    }

    int frameCount() const { return m_frameCount; }

private:
    QProcess m_process;
    QString m_framesDirectory;
    int m_frameCount = 0;
};

// -- captions ---------------------------------------------------------------
//
// Captions are burned in by ffmpeg from an ASS file the driver writes before
// recording. The driver owns the timeline (frames are counted, not timed), so
// the cue times are exact multiples of 1/fps.

QString assTime(double seconds)
{
    const int total = static_cast<int>(std::lround(seconds * 100.0));
    const int centis = total % 100;
    const int totalSeconds = total / 100;
    return QStringLiteral("%1:%2:%3.%4")
        .arg(totalSeconds / 3600, 1, 10, QLatin1Char('0'))
        .arg((totalSeconds / 60) % 60, 2, 10, QLatin1Char('0'))
        .arg(totalSeconds % 60, 2, 10, QLatin1Char('0'))
        .arg(centis, 2, 10, QLatin1Char('0'));
}

QString assEscape(const QString &text)
{
    QString escaped = text;
    escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    escaped.replace(QLatin1Char('{'), QStringLiteral("\\{"));
    escaped.replace(QLatin1Char('}'), QStringLiteral("\\}"));
    escaped.replace(QLatin1Char('\n'), QStringLiteral("\\N"));
    return escaped;
}

struct Cue {
    double start = 0.0;
    double end = 0.0;
    QString text;
};

QString assDocument(const QList<Cue> &cues)
{
    QString document = QStringLiteral(
        "[Script Info]\n"
        "ScriptType: v4.00+\n"
        "PlayResX: 1920\n"
        "PlayResY: 1080\n"
        "WrapStyle: 0\n"
        "ScaledBorderAndShadow: yes\n"
        "\n"
        "[V4+ Styles]\n"
        "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, "
        "Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, "
        "Alignment, MarginL, MarginR, MarginV, Encoding\n"
        "Style: Caption,Segoe UI,34,&H00FFFFFF,&H00FFFFFF,&H00000000,&H900C1018,0,0,0,0,100,100,0,0,1,2,0,2,120,120,36,1\n"
        "\n"
        "[Events]\n"
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n");
    for (const Cue &cue : cues) {
        if (cue.end <= cue.start || cue.text.trimmed().isEmpty()) {
            continue;
        }
        document += QStringLiteral("Dialogue: 0,%1,%2,Caption,,0,0,0,,%3\n")
                        .arg(assTime(cue.start), assTime(cue.end), assEscape(cue.text));
    }
    return document;
}

// -- widget lookup ----------------------------------------------------------

template <typename T>
QList<T *> visibleChildren(QWidget *root)
{
    QList<T *> result;
    for (T *child : root->findChildren<T *>()) {
        if (child->isVisible()) {
            result.append(child);
        }
    }
    return result;
}

QPushButton *findButton(QWidget *root, const QString &text)
{
    const QList<QPushButton *> buttons = visibleChildren<QPushButton>(root);
    for (QPushButton *button : buttons) {
        if (button->text() == text) {
            return button;
        }
    }
    for (QPushButton *button : buttons) {
        if (button->text().contains(text, Qt::CaseInsensitive)) {
            return button;
        }
    }
    return nullptr;
}

QLineEdit *findLineEdit(QWidget *root, const QString &placeholderPrefix)
{
    for (QLineEdit *edit : visibleChildren<QLineEdit>(root)) {
        if (edit->placeholderText().startsWith(placeholderPrefix, Qt::CaseInsensitive)) {
            return edit;
        }
    }
    return nullptr;
}

QComboBox *findCombo(QWidget *root, const QString &accessibleName)
{
    for (QComboBox *combo : visibleChildren<QComboBox>(root)) {
        if (combo->accessibleName() == accessibleName) {
            return combo;
        }
    }
    return nullptr;
}

QStringList visibleTexts(QWidget *root)
{
    QStringList texts;
    for (QLabel *label : visibleChildren<QLabel>(root)) {
        texts << label->text();
    }
    for (QPushButton *button : visibleChildren<QPushButton>(root)) {
        texts << button->text();
    }
    for (QLineEdit *edit : visibleChildren<QLineEdit>(root)) {
        texts << edit->text();
    }
    for (QComboBox *combo : visibleChildren<QComboBox>(root)) {
        for (int index = 0; index < combo->count(); ++index) {
            texts << combo->itemText(index);
        }
        texts << combo->currentText();
    }
    for (QListWidget *list : visibleChildren<QListWidget>(root)) {
        for (int row = 0; row < list->count(); ++row) {
            texts << list->item(row)->text();
        }
    }
    for (QTabWidget *tabs : visibleChildren<QTabWidget>(root)) {
        for (int index = 0; index < tabs->count(); ++index) {
            texts << tabs->tabText(index);
        }
    }
    return texts;
}

bool uiContains(QWidget *root, const QString &needle)
{
    const QStringList texts = visibleTexts(root);
    for (const QString &text : texts) {
        if (text.contains(needle, Qt::CaseInsensitive)) {
            return true;
        }
    }
    return false;
}

// -- script runner ----------------------------------------------------------

struct Chapter {
    QString id;
    QString title;
    QString caption;
    QJsonArray actions;
};

struct Script {
    QString id;
    QString title;
    QString persona;
    QDate anchor;
    QString database;
    bool readOnly = false;
    QList<Chapter> chapters;
    bool valid = false;
    QString error;
};

QDate parseDate(const QString &text, const QDate &fallback)
{
    const QDate date = QDate::fromString(text, Qt::ISODate);
    return date.isValid() ? date : fallback;
}

Script loadScript(const QString &path)
{
    Script script;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        script.error = QStringLiteral("cannot read %1").arg(path);
        return script;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        script.error = QStringLiteral("%1: %2").arg(path, parseError.errorString());
        return script;
    }
    const QJsonObject root = document.object();
    script.id = root.value(QStringLiteral("id")).toString();
    script.title = root.value(QStringLiteral("title")).toString();
    script.persona = root.value(QStringLiteral("persona")).toString();
    script.anchor = parseDate(root.value(QStringLiteral("anchor")).toString(), QDate::currentDate());
    script.database = root.value(QStringLiteral("database")).toString();
    script.readOnly = root.value(QStringLiteral("readOnly")).toBool(false);
    for (const QJsonValue &value : root.value(QStringLiteral("chapters")).toArray()) {
        const QJsonObject object = value.toObject();
        Chapter chapter;
        chapter.id = object.value(QStringLiteral("id")).toString();
        chapter.title = object.value(QStringLiteral("title")).toString();
        chapter.caption = object.value(QStringLiteral("caption")).toString();
        chapter.actions = object.value(QStringLiteral("actions")).toArray();
        script.chapters.append(chapter);
    }
    if (script.chapters.isEmpty()) {
        script.error = QStringLiteral("%1: no chapters").arg(path);
        return script;
    }
    script.valid = true;
    return script;
}

// One cue per held action. A caption stays until the next one replaces it, so
// the burned-in text always describes the state on screen.
QList<Cue> buildCues(const Chapter &chapter)
{
    QList<Cue> cues;
    QString sticky = chapter.caption.isEmpty() ? chapter.title : chapter.caption;
    double time = 0.0;
    for (const QJsonValue &value : chapter.actions) {
        const QJsonObject action = value.toObject();
        if (action.contains(QStringLiteral("caption"))) {
            sticky = action.value(QStringLiteral("caption")).toString();
        }
        const double hold = action.value(QStringLiteral("hold")).toDouble(0.0);
        if (hold <= 0.0) {
            continue;
        }
        if (!cues.isEmpty() && cues.last().text == sticky
            && qFuzzyCompare(cues.last().end + 1.0, time + 1.0)) {
            cues.last().end = time + hold;
        } else {
            cues.append(Cue{time, time + hold, sticky});
        }
        time += hold;
    }
    return cues;
}

class DemoRunner {
public:
    DemoRunner(QWidget *window, MainWindow *mainWindow, FrameSink *sink)
        : m_window(window)
        , m_mainWindow(mainWindow)
        , m_sink(sink)
    {
    }

    bool runChapter(const Chapter &chapter, QString *error)
    {
        for (const QJsonValue &value : chapter.actions) {
            if (!runAction(value.toObject(), error)) {
                return false;
            }
        }
        return true;
    }

    int framesWritten() const { return m_frames; }

private:
    void process()
    {
        for (int i = 0; i < 3; ++i) {
            QApplication::processEvents(QEventLoop::AllEvents, 5);
        }
    }

    bool waitForText(const QString &needle, QString *error)
    {
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 20000) {
            process();
            if (uiContains(m_window, needle)) {
                return true;
            }
            QThread::msleep(10);
        }
        *error = QStringLiteral("timed out waiting for '%1'").arg(needle);
        return false;
    }

    bool runAction(const QJsonObject &action, QString *error)
    {
        // A modal dialog would block the driver forever. A scripted action may
        // ask to confirm the standard question dialog; anything else is closed
        // after a moment and the action fails.
        const bool confirmModal = action.value(QStringLiteral("confirm")).toBool(false);
        bool modalSeen = false;
        QTimer modalGuard;
        modalGuard.setSingleShot(true);
        modalGuard.setInterval(800);
        QObject::connect(&modalGuard, &QTimer::timeout, [&modalSeen, confirmModal] {
            QWidget *modal = QApplication::activeModalWidget();
            if (modal == nullptr) {
                return;
            }
            if (confirmModal) {
                if (auto *box = qobject_cast<QMessageBox *>(modal)) {
                    if (QAbstractButton *yes = box->button(QMessageBox::Yes)) {
                        yes->click();
                        return;
                    }
                }
                if (auto *button = modal->findChild<QPushButton *>()) {
                    button->click();
                    return;
                }
            }
            modalSeen = true;
            modal->close();
        });
        modalGuard.start();

        bool ok = true;
        if (action.contains(QStringLiteral("navigate"))) {
            const int page = action.value(QStringLiteral("navigate")).toInt();
            if (page < 0 || page >= m_mainWindow->workspaceCount()) {
                *error = QStringLiteral("navigate: page %1 does not exist").arg(page);
                ok = false;
            } else {
                m_mainWindow->navigateTo(page);
                process();
            }
        } else if (action.contains(QStringLiteral("click"))) {
            const QString text = action.value(QStringLiteral("click")).toString();
            QPushButton *button = findButton(m_window, text);
            if (button == nullptr) {
                *error = QStringLiteral("click: no visible button '%1'").arg(text);
                ok = false;
            } else if (!button->isEnabled()) {
                *error = QStringLiteral("click: button '%1' is disabled").arg(text);
                ok = false;
            } else {
                QTest::mouseClick(button, Qt::LeftButton, Qt::NoModifier, button->rect().center());
                process();
            }
        } else if (action.contains(QStringLiteral("capture"))) {
            QLineEdit *edit = findLineEdit(m_window, QStringLiteral("Quick capture"));
            if (edit == nullptr) {
                *error = QStringLiteral("capture: quick capture field not visible");
                ok = false;
            } else {
                edit->setFocus();
                const QString text = action.value(QStringLiteral("capture")).toString();
                edit->setText(text);
                process();
                QPushButton *button = findButton(m_window, QStringLiteral("Capture"));
                if (button != nullptr && button->isEnabled()) {
                    QTest::mouseClick(button, Qt::LeftButton, Qt::NoModifier, button->rect().center());
                    process();
                }
            }
        } else if (action.contains(QStringLiteral("search"))) {
            QLineEdit *edit = findLineEdit(m_window, QStringLiteral("Search responsibilities"));
            if (edit == nullptr) {
                *error = QStringLiteral("search: responsibilities search not visible");
                ok = false;
            } else {
                edit->setText(action.value(QStringLiteral("search")).toString());
                process();
            }
        } else if (action.contains(QStringLiteral("type"))) {
            const QJsonObject spec = action.value(QStringLiteral("type")).toObject();
            QLineEdit *edit = findLineEdit(m_window, spec.value(QStringLiteral("placeholder")).toString());
            if (edit == nullptr) {
                *error = QStringLiteral("type: no line edit with that placeholder");
                ok = false;
            } else {
                edit->setText(spec.value(QStringLiteral("text")).toString());
                process();
            }
        } else if (action.contains(QStringLiteral("combo"))) {
            const QJsonObject spec = action.value(QStringLiteral("combo")).toObject();
            QComboBox *combo = nullptr;
            if (spec.contains(QStringLiteral("index"))) {
                const QList<QComboBox *> combos = visibleChildren<QComboBox>(m_window);
                const int index = spec.value(QStringLiteral("index")).toInt();
                combo = index >= 0 && index < combos.size() ? combos.at(index) : nullptr;
            } else {
                combo = findCombo(m_window, spec.value(QStringLiteral("name")).toString());
            }
            if (combo == nullptr) {
                *error = QStringLiteral("combo: no matching combo box is visible");
                ok = false;
            } else if (spec.contains(QStringLiteral("text"))) {
                const int index = combo->findText(spec.value(QStringLiteral("text")).toString(),
                                                  Qt::MatchContains);
                if (index < 0) {
                    *error = QStringLiteral("combo: value not found");
                    ok = false;
                } else {
                    combo->setCurrentIndex(index);
                    process();
                }
            } else {
                combo->setCurrentIndex(spec.value(QStringLiteral("index")).toInt());
                process();
            }
        } else if (action.contains(QStringLiteral("tab"))) {
            QList<QTabWidget *> tabs = visibleChildren<QTabWidget>(m_window);
            if (tabs.isEmpty()) {
                *error = QStringLiteral("tab: no tab widget visible");
                ok = false;
            } else {
                tabs.front()->setCurrentIndex(action.value(QStringLiteral("tab")).toInt());
                process();
            }
        } else if (action.contains(QStringLiteral("spin"))) {
            const QJsonObject spec = action.value(QStringLiteral("spin")).toObject();
            const int index = spec.value(QStringLiteral("index")).toInt();
            const double value = spec.value(QStringLiteral("value")).toDouble();
            const bool isDouble = spec.value(QStringLiteral("type")).toString() != QLatin1String("int");
            if (isDouble) {
                const QList<QDoubleSpinBox *> boxes = visibleChildren<QDoubleSpinBox>(m_window);
                if (index < 0 || index >= boxes.size()) {
                    *error = QStringLiteral("spin: no visible double spin box %1").arg(index);
                    ok = false;
                } else {
                    boxes.at(index)->setValue(value);
                    process();
                }
            } else {
                const QList<QSpinBox *> boxes = visibleChildren<QSpinBox>(m_window);
                if (index < 0 || index >= boxes.size()) {
                    *error = QStringLiteral("spin: no visible spin box %1").arg(index);
                    ok = false;
                } else {
                    boxes.at(index)->setValue(static_cast<int>(value));
                    process();
                }
            }
        } else if (action.contains(QStringLiteral("selectRow"))) {
            const QJsonObject spec = action.value(QStringLiteral("selectRow")).toObject();
            int row = spec.value(QStringLiteral("row")).toInt(0);
            if (spec.contains(QStringLiteral("name")) || spec.contains(QStringLiteral("listIndex"))) {
                QListWidget *list = nullptr;
                if (spec.contains(QStringLiteral("name"))) {
                    for (QListWidget *candidate : visibleChildren<QListWidget>(m_window)) {
                        if (candidate->accessibleName() == spec.value(QStringLiteral("name")).toString()) {
                            list = candidate;
                            break;
                        }
                    }
                } else {
                    const QList<QListWidget *> lists = visibleChildren<QListWidget>(m_window);
                    const int index = spec.value(QStringLiteral("listIndex")).toInt();
                    list = index >= 0 && index < lists.size() ? lists.at(index) : nullptr;
                }
                if (spec.contains(QStringLiteral("text")) && list != nullptr) {
                    const QString needle = spec.value(QStringLiteral("text")).toString();
                    row = -1;
                    for (int item = 0; item < list->count(); ++item) {
                        if (list->item(item)->text().contains(needle, Qt::CaseInsensitive)) {
                            row = item;
                            break;
                        }
                    }
                }
                if (list == nullptr || row < 0 || row >= list->count()) {
                    *error = QStringLiteral("selectRow: list row %1 does not exist").arg(row);
                    ok = false;
                } else {
                    list->setCurrentRow(row);
                    process();
                }
            } else {
                const int tableIndex = spec.value(QStringLiteral("table")).toInt(0);
                const QList<QTableView *> tables = visibleChildren<QTableView>(m_window);
                if (tableIndex < 0 || tableIndex >= tables.size() || row < 0
                    || row >= tables.at(tableIndex)->model()->rowCount()) {
                    *error = QStringLiteral("selectRow: table %1 row %2 does not exist").arg(tableIndex).arg(row);
                    ok = false;
                } else {
                    tables.at(tableIndex)->setCurrentIndex(tables.at(tableIndex)->model()->index(row, 0));
                    process();
                }
            }
        } else if (action.contains(QStringLiteral("scroll"))) {
            const int value = action.value(QStringLiteral("scroll")).toInt();
            QScrollBar *bar = nullptr;
            for (QScrollArea *area : visibleChildren<QScrollArea>(m_window)) {
                if (area->verticalScrollBar()->maximum() > 0) {
                    bar = area->verticalScrollBar();
                    break;
                }
            }
            if (bar == nullptr) {
                // Nothing scrolls on a page that fits: a no-op, like the user
                // scrolling at the end.
            } else {
                bar->setValue(value);
                process();
            }
        } else if (action.contains(QStringLiteral("trigger"))) {
            const QString text = action.value(QStringLiteral("trigger")).toString();
            QList<QAction *> candidates;
            for (QAction *menuAction : m_mainWindow->menuBar()->actions()) {
                if (QMenu *menu = menuAction->menu()) {
                    // Menus refresh their actions in aboutToShow; emitting it
                    // gives the same state a user would see when opening it.
                    QMetaObject::invokeMethod(menu, "aboutToShow", Qt::DirectConnection);
                    candidates.append(menu->actions());
                }
            }
            process();
            candidates.append(m_window->findChildren<QAction *>());
            QAction *found = nullptr;
            for (QAction *candidate : candidates) {
                if (candidate->isEnabled() && candidate->text().contains(text, Qt::CaseInsensitive)) {
                    found = candidate;
                    break;
                }
            }
            if (found == nullptr) {
                *error = QStringLiteral("trigger: no enabled action '%1'").arg(text);
                ok = false;
            } else {
                found->trigger();
                process();
            }
        } else if (action.contains(QStringLiteral("waitFor"))) {
            ok = waitForText(action.value(QStringLiteral("waitFor")).toString(), error);
        }
        modalGuard.stop();
        if (modalSeen) {
            *error = QStringLiteral("a modal dialog opened and was closed");
            return false;
        }
        if (!ok) {
            return false;
        }

        const double hold = action.value(QStringLiteral("hold")).toDouble(0.0);
        QString expected;
        if (action.contains(QStringLiteral("expect"))) {
            expected = action.value(QStringLiteral("expect")).toString();
            if (!uiContains(m_window, expected)) {
                *error = QStringLiteral("expected '%1' after the action").arg(expected);
                return false;
            }
        }
        if (hold > 0.0) {
            return holdFrames(grab(), static_cast<int>(std::lround(hold * kFps)), error);
        }
        return true;
    }

    QImage grab()
    {
        const QPixmap pixmap = m_window->grab();
        QImage image = pixmap.toImage().convertToFormat(QImage::Format_RGBA8888);
        if (image.size() != QSize(kWidth, kHeight)) {
            image = image.scaled(QSize(kWidth, kHeight), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        }
        return image;
    }

    bool holdFrames(const QImage &image, int frames, QString *error)
    {
        frames = std::max(1, frames);
        for (int i = 0; i < frames; ++i) {
            if (!m_sink->write(image)) {
                *error = QStringLiteral("writing a frame failed");
                return false;
            }
            ++m_frames;
        }
        return true;
    }

    QWidget *m_window = nullptr;
    MainWindow *m_mainWindow = nullptr;
    FrameSink *m_sink = nullptr;
    int m_frames = 0;
};

// -- offline outputs --------------------------------------------------------

struct ChapterTiming {
    QString id;
    QString title;
    double start = 0.0;
    double duration = 0.0;
    bool recorded = false;
};

QList<ChapterTiming> chapterTimings(const Script &script, const QString &clipsDir)
{
    QList<ChapterTiming> timings;
    double time = 0.0;
    for (const Chapter &chapter : script.chapters) {
        ChapterTiming timing{chapter.id, chapter.title, time, 0.0, false};
        QFile manifest(QStringLiteral("%1/%2/%3.mp4.chapter.json").arg(clipsDir, script.id, chapter.id));
        if (manifest.open(QIODevice::ReadOnly)) {
            const QJsonObject object = QJsonDocument::fromJson(manifest.readAll()).object();
            timing.duration = object.value(QStringLiteral("durationSeconds")).toDouble();
            timing.recorded = timing.duration > 0.0;
        }
        timings.append(timing);
        time += timing.duration;
    }
    return timings;
}

QString ffmetaEscape(const QString &text)
{
    QString escaped = text;
    escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    escaped.replace(QLatin1Char('='), QStringLiteral("\\="));
    escaped.replace(QLatin1Char(';'), QStringLiteral("\\;"));
    escaped.replace(QLatin1Char('#'), QStringLiteral("\\#"));
    escaped.replace(QLatin1Char('\n'), QStringLiteral("\\\n"));
    return escaped;
}

QString ffmetadata(const Script &script, const QList<ChapterTiming> &timings)
{
    QString document = QStringLiteral(";FFMETADATA1\ntitle=%1\n").arg(ffmetaEscape(script.title));
    for (const ChapterTiming &timing : timings) {
        if (!timing.recorded) {
            continue;
        }
        const qint64 startMs = static_cast<qint64>(std::llround(timing.start * 1000.0));
        const qint64 endMs = static_cast<qint64>(std::llround((timing.start + timing.duration) * 1000.0));
        document += QStringLiteral("[CHAPTER]\nTIMEBASE=1/1000\nSTART=%1\nEND=%2\ntitle=%3\n")
                        .arg(startMs)
                        .arg(endMs)
                        .arg(ffmetaEscape(timing.title));
    }
    return document;
}

int runCoverage(const QStringList &arguments)
{
    const QString inventoryPath = argValue(arguments, QStringLiteral("--inventory"));
    const QString scriptsDir = argValue(arguments, QStringLiteral("--scripts"));
    const QString clipsDir = argValue(arguments, QStringLiteral("--clips"));
    const QString outputPath = argValue(arguments, QStringLiteral("--output"));
    if (inventoryPath.isEmpty() || scriptsDir.isEmpty() || clipsDir.isEmpty() || outputPath.isEmpty()) {
        logError(QStringLiteral("--coverage needs --inventory, --scripts, --clips and --output"));
        return 2;
    }
    QFile inventoryFile(inventoryPath);
    if (!inventoryFile.open(QIODevice::ReadOnly)) {
        logError(QStringLiteral("cannot read %1").arg(inventoryPath));
        return 2;
    }
    const QJsonObject inventory = QJsonDocument::fromJson(inventoryFile.readAll()).object();

    QSet<QString> verifiedVideos;
    QFile verifiedFile(clipsDir + QStringLiteral("/verified.txt"));
    if (verifiedFile.open(QIODevice::ReadOnly)) {
        for (const QString &line : QString::fromUtf8(verifiedFile.readAll()).split(QLatin1Char('\n'))) {
            if (!line.trimmed().isEmpty()) {
                verifiedVideos.insert(line.trimmed());
            }
        }
    }

    QHash<QString, QList<ChapterTiming>> videos;
    const QDir scripts(scriptsDir);
    for (const QString &name : scripts.entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
        const Script script = loadScript(scripts.filePath(name));
        if (!script.valid || script.id.isEmpty()) {
            logError(QStringLiteral("coverage: cannot load %1").arg(name));
            return 3;
        }
        videos.insert(script.id, chapterTimings(script, clipsDir));
    }

    QJsonArray features;
    int covered = 0;
    int verified = 0;
    int notCovered = 0;
    for (const QJsonValue &value : inventory.value(QStringLiteral("features")).toArray()) {
        const QJsonObject feature = value.toObject();
        QJsonObject entry{
            {QStringLiteral("id"), feature.value(QStringLiteral("id"))},
            {QStringLiteral("title"), feature.value(QStringLiteral("title"))},
            {QStringLiteral("specificationRef"), feature.value(QStringLiteral("specificationRef"))},
            {QStringLiteral("video"), feature.value(QStringLiteral("video"))},
            {QStringLiteral("chapter"), feature.value(QStringLiteral("chapter"))},
            {QStringLiteral("startSeconds"), -1},
            {QStringLiteral("endSeconds"), -1},
            {QStringLiteral("scenario"), feature.value(QStringLiteral("scenario"))},
            {QStringLiteral("expectedBehavior"), feature.value(QStringLiteral("expectedBehavior"))},
            {QStringLiteral("evidence"), feature.value(QStringLiteral("evidence"))},
            {QStringLiteral("verified"), false},
        };
        const QString video = entry.value(QStringLiteral("video")).toString();
        const QString chapter = entry.value(QStringLiteral("chapter")).toString();
        bool found = false;
        for (const ChapterTiming &timing : videos.value(video)) {
            if (timing.id == chapter && timing.recorded) {
                entry[QStringLiteral("startSeconds")] = timing.start;
                entry[QStringLiteral("endSeconds")] = timing.start + timing.duration;
                entry[QStringLiteral("status")] = QStringLiteral("covered");
                const bool isVerified = verifiedVideos.contains(video);
                entry[QStringLiteral("verified")] = isVerified;
                ++covered;
                if (isVerified) {
                    ++verified;
                }
                found = true;
                break;
            }
        }
        if (!found) {
            entry[QStringLiteral("status")] = QStringLiteral("not-covered");
            entry[QStringLiteral("reason")] = feature.value(QStringLiteral("reason")).toString(
                QStringLiteral("no recorded chapter"));
            ++notCovered;
        }
        features.append(entry);
    }

    QJsonObject document{
        {QStringLiteral("schemaVersion"), 1},
        {QStringLiteral("inventory"), QFileInfo(inventoryPath).fileName()},
        {QStringLiteral("features"), features},
        {QStringLiteral("summary"), QJsonObject{
             {QStringLiteral("total"), features.size()},
             {QStringLiteral("covered"), covered},
             {QStringLiteral("verified"), verified},
             {QStringLiteral("notCovered"), notCovered},
         }},
    };
    QFile output(outputPath);
    if (!output.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        logError(QStringLiteral("cannot write %1").arg(outputPath));
        return 2;
    }
    output.write(QJsonDocument(document).toJson(QJsonDocument::Indented));
    logLine(QStringLiteral("coverage: %1 features, %2 covered, %3 verified, %4 not covered")
                .arg(features.size())
                .arg(covered)
                .arg(verified)
                .arg(notCovered));
    return 0;
}

} // namespace

int main(int argc, char *argv[])
{
    // Deterministic pixels: one device pixel per logical pixel, English
    // formatting regardless of the machine locale.
    qputenv("QT_SCALE_FACTOR", qgetenv("QT_SCALE_FACTOR").isEmpty() ? "1" : qgetenv("QT_SCALE_FACTOR"));
    QApplication application(argc, argv);
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("Equilorien"));
    QCoreApplication::setApplicationName(QStringLiteral("Equilorien Demo"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.1.0"));

    const QStringList arguments = application.arguments();
    if (hasFlag(arguments, QStringLiteral("--coverage"))) {
        return runCoverage(arguments);
    }
    const QString scriptPath = argValue(arguments, QStringLiteral("--script"));
    if (scriptPath.isEmpty()) {
        logError(QStringLiteral("--script is required"));
        return 2;
    }
    Script script = loadScript(scriptPath);
    if (!script.valid) {
        logError(script.error);
        return 2;
    }
    const QString anchorOverride = argValue(arguments, QStringLiteral("--anchor"));
    const QDate anchor = anchorOverride.isEmpty() ? script.anchor : parseDate(anchorOverride, script.anchor);

    if (hasFlag(arguments, QStringLiteral("--list-chapters"))) {
        for (const Chapter &chapter : script.chapters) {
            logLine(chapter.id);
        }
        return 0;
    }

    if (hasFlag(arguments, QStringLiteral("--ffmeta"))) {
        const QString clipsDir = argValue(arguments, QStringLiteral("--clips"));
        const QString outputPath = argValue(arguments, QStringLiteral("--output"));
        if (clipsDir.isEmpty() || outputPath.isEmpty()) {
            logError(QStringLiteral("--ffmeta needs --clips and --output"));
            return 2;
        }
        QFile output(outputPath);
        if (!output.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            logError(QStringLiteral("cannot write %1").arg(outputPath));
            return 2;
        }
        output.write(ffmetadata(script, chapterTimings(script, clipsDir)).toUtf8());
        return 0;
    }
    if (hasFlag(arguments, QStringLiteral("--coverage"))) {
        return runCoverage(arguments);
    }

    const QString database = argValue(arguments, QStringLiteral("--database"), script.database);
    if (database.isEmpty()) {
        logError(QStringLiteral("--database is required (or set 'database' in the script)"));
        return 2;
    }
    const QString absoluteDatabase = QFileInfo(database).absoluteFilePath();

    QSettings settings;
    settings.clear();

    if (hasFlag(arguments, QStringLiteral("--seed-only"))) {
        for (const QString &suffix : {QString(), QStringLiteral("-wal"), QStringLiteral("-shm")}) {
            QFile::remove(absoluteDatabase + suffix);
        }
        QDir().mkpath(QFileInfo(absoluteDatabase).absolutePath());

        ApplicationWorkspaceFacade facade;
        const QString openError = facade.openOrCreate(absoluteDatabase);
        if (!openError.isEmpty()) {
            logError(openError);
            return 3;
        }
        auto workspace = application::Workspace::open(absoluteDatabase.toStdString());
        if (!workspace) {
            logError(QStringLiteral("workspace open failed"));
            return 3;
        }
        QJsonObject merged;
        const QStringList personas = script.persona.split(QLatin1Char(','), Qt::SkipEmptyParts);
        if (personas.isEmpty()) {
            logError(QStringLiteral("the script names no dataset persona"));
            return 3;
        }
        for (const QString &persona : personas) {
            const demo::SeedResult result =
                demo::seedDataset(persona.trimmed(), facade, *workspace.value(), anchor);
            if (!result.ok) {
                logError(QStringLiteral("seeding failed: %1").arg(result.error));
                return 3;
            }
            for (auto it = result.summary.begin(); it != result.summary.end(); ++it) {
                if (it.value().isDouble() && merged.contains(it.key())) {
                    merged[it.key()] = merged.value(it.key()).toInt() + it.value().toInt();
                } else if (it.value().isDouble()) {
                    merged[it.key()] = it.value().toInt();
                } else {
                    merged[it.key()] = it.value();
                }
            }
        }
        QJsonObject summary = merged;
        summary[QStringLiteral("script")] = script.id;
        summary[QStringLiteral("database")] = absoluteDatabase;
        summary[QStringLiteral("anchor")] = anchor.toString(Qt::ISODate);
        summary[QStringLiteral("personas")] = script.persona;
        QFile manifest(absoluteDatabase + QStringLiteral(".seed.json"));
        manifest.open(QIODevice::WriteOnly | QIODevice::Truncate);
        manifest.write(QJsonDocument(summary).toJson(QJsonDocument::Indented));
        logLine(QStringLiteral("seeded %1 (%2) at %3")
                    .arg(script.persona, script.id, anchor.toString(Qt::ISODate)));
        return 0;
    }

    const QString chapterSelector = argValue(arguments, QStringLiteral("--chapter"), QStringLiteral("0"));
    int chapterIndex = -1;
    for (int index = 0; index < script.chapters.size(); ++index) {
        if (script.chapters.at(index).id == chapterSelector || QString::number(index) == chapterSelector) {
            chapterIndex = index;
            break;
        }
    }
    if (chapterIndex < 0) {
        logError(QStringLiteral("chapter '%1' not found").arg(chapterSelector));
        return 2;
    }
    const Chapter &chapter = script.chapters.at(chapterIndex);

    const QString out = argValue(arguments, QStringLiteral("--out"));
    const QString framesDir = argValue(arguments, QStringLiteral("--frames"));
    if (out.isEmpty() && framesDir.isEmpty()) {
        logError(QStringLiteral("--out or --frames is required"));
        return 2;
    }

    ApplicationWorkspaceFacade facade;
    const QString openError = script.readOnly ? facade.openWorkspaceReadOnly(absoluteDatabase)
                                              : facade.openOrCreate(absoluteDatabase);
    if (!openError.isEmpty()) {
        logError(openError);
        return 3;
    }

    MainWindow window(&facade);
    window.resize(kWidth, kHeight);
    window.show();
    for (int i = 0; i < 20; ++i) {
        QApplication::processEvents(QEventLoop::AllEvents, 10);
    }

    FrameSink sink;
    const QList<Cue> cues = buildCues(chapter);
    QString assPath;
    if (out.isEmpty()) {
        QDir().mkpath(framesDir);
    } else {
        assPath = out + QStringLiteral(".ass");
        QFile assFile(assPath);
        if (!assFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            logError(QStringLiteral("cannot write %1").arg(assPath));
            return 4;
        }
        assFile.write(assDocument(cues).toUtf8());
    }
    if (!sink.open(out, framesDir, assPath)) {
        return 4;
    }
    DemoRunner runner(&window, &window, &sink);
    QString error;
    if (!runner.runChapter(chapter, &error)) {
        logError(QStringLiteral("chapter '%1' failed: %2").arg(chapter.id, error));
        sink.close();
        return 5;
    }
    if (!sink.close()) {
        return 4;
    }

    const QJsonObject chapterManifest{
        {QStringLiteral("script"), script.id},
        {QStringLiteral("chapter"), chapter.id},
        {QStringLiteral("title"), chapter.title},
        {QStringLiteral("caption"), chapter.caption},
        {QStringLiteral("persona"), script.persona},
        {QStringLiteral("anchor"), anchor.toString(Qt::ISODate)},
        {QStringLiteral("chapterIndex"), chapterIndex},
        {QStringLiteral("frames"), sink.frameCount()},
        {QStringLiteral("fps"), kFps},
        {QStringLiteral("durationSeconds"), sink.frameCount() / double(kFps)},
        {QStringLiteral("width"), kWidth},
        {QStringLiteral("height"), kHeight},
    };
    const QString manifestPath = (out.isEmpty() ? framesDir : out) + QStringLiteral(".chapter.json");
    QFile manifestFile(manifestPath);
    if (manifestFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        manifestFile.write(QJsonDocument(chapterManifest).toJson(QJsonDocument::Indented));
    }
    logLine(QStringLiteral("recorded %1 chapter %2: %3 frames (%4s)")
                .arg(script.id, chapter.id)
                .arg(sink.frameCount())
                .arg(QString::number(sink.frameCount() / double(kFps), 'f', 1)));
    return 0;
}
